#include "starlight/asset/AssetSystem.hh"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <kcore/Random.hh>
#include <kcore/runtime/ThreadSafeQueue.hh>
#include <kcore/serialization/Json.hh>
#include <latch>
#include <limits>
#include <new>
#include <span>
#include <thread>
#include <type_traits>
#include <variant>

#include "EmbeddedImageFixture.hh"
#include "SkyboxShaderFixture.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/asset/loaders/GltfFiles.hh"
#include "starlight/asset/loaders/GltfLoader.hh"
#include "starlight/asset/loaders/GltfTangents.hh"
#include "starlight/asset/loaders/ImageLoader.hh"
#include "starlight/geometry/GeometryDataBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/renderer/RenderExecutor.hh"
#include "starlight/renderer/Renderer.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"
#include "starlight/renderer/primitives/PrimitivePool.hh"
#include "starlight/scene/RenderRequestBuilder.hh"
#include "starlight/scene/Scene.hh"
#include "starlight/scene/SceneResourceLoader.hh"
#include "starlight/scene/SceneSerializer.hh"

namespace {

using namespace sl;

static_assert(not std::is_constructible_v<ShaderAsset, RendererProxy>);
static_assert(
    not std::is_constructible_v<ShaderAsset, RendererProxy, kc::Path>
);
static_assert(not std::is_constructible_v<TextureAsset, RendererProxy>);
static_assert(not std::is_default_constructible_v<SamplerAsset>);
static_assert(not std::is_constructible_v<GeometryAsset, RendererProxy>);
static_assert(not std::is_constructible_v<RenderRequestBuilder, RenderRequest>);

template <typename Asset>
concept PublicSamplerFactory =
    requires(RendererProxy& proxy, const SamplerDescription& description) {
        Asset::create(proxy, description);
    };
static_assert(not PublicSamplerFactory<SamplerAsset>);

class TestEncoder : public RenderPassEncoder {
   public:
    AttachmentFormats formats;
    std::vector<IndexRange> indexedDraws;
    std::vector<DeviceBufferSlice> indexBindings;
    std::vector<std::vector<ShaderParameterBlock>> parameterBindings;

    Result<AttachmentFormats> attachmentFormats() const override {
        return formats;
    }

    Result<void> setPipeline(GraphicsPipelineHandle) override { return {}; }
    Result<void> setVertexBuffer(const DeviceBufferSlice&) override {
        return {};
    }
    Result<void> setIndexBuffer(const DeviceBufferSlice& slice) override {
        indexBindings.push_back(slice);
        return {};
    }
    Result<void> setShaderParameters(
        std::span<const ShaderParameterBlock> parameters,
        const ShaderResourceDependencies&
    ) override {
        parameterBindings.emplace_back(parameters.begin(), parameters.end());
        return {};
    }
    Result<void> draw(u32) override { return {}; }
    Result<void> drawIndexed(const IndexedDrawDescription& draw) override {
        indexedDraws.push_back({draw.firstIndex, draw.indexCount});
        return {};
    }
};

class TestRecorder : public RenderPassRecorder {
   public:
    TestEncoder encoder;
    Opt<TextureFormat> resolvedColorFormat{TextureFormat::bgra8unorm};
    std::vector<Opt<DepthAttachment>> depthAttachments;

    Result<Vec2u> acquireDrawableSize(SurfaceHandle) override {
        return Error::unexpected(ErrorCode::notImplemented, "No drawable");
    }

    Result<TextureHandle> acquireSampledDepthTexture(
        const DepthTextureDescription&
    ) override {
        return Error::unexpected(
            ErrorCode::notImplemented, "No depth allocator"
        );
    }

    Result<TextureHandle> acquireSampledColorTexture(
        const ColorTextureDescription&
    ) override {
        return Error::unexpected(
            ErrorCode::notImplemented, "No color allocator"
        );
    }

    Result<void> renderPass(
        const RenderPassDescription& description,
        const RenderPassCallback& record
    ) override {
        depthAttachments.push_back(description.depthAttachment);
        encoder.formats = {};
        if (not description.colorAttachments.empty()) {
            encoder.formats.color = resolvedColorFormat;
        }
        if (description.depthAttachment) {
            encoder.formats.depth = description.depthAttachment->format;
        }
        return record(encoder);
    }
};

class TestDevice : public RenderDevice {
   public:
    TestRecorder recorder;

    std::unordered_map<ShaderHandle, ShaderDescription> shaders;
    std::unordered_map<TextureHandle, TextureUploadData> textures;
    std::unordered_map<SamplerHandle, SamplerDescription> samplers;
    std::unordered_map<DeviceBufferHandle, DeviceBufferDescription> buffers;
    std::vector<Str> events;
    u32 pipelineCount{0};
    std::vector<GraphicsPipelineDescription> pipelineDescriptions;
    bool busy{false};
    bool failVertexBuffer{false};
    bool failIndexBuffer{false};
    bool throwOnIndexBuffer{false};
    u32 bufferAttempts{0};
    u32 failBufferAttempt{0};
    bool failTextureCreation{false};
    size_t textureLimit{std::numeric_limits<size_t>::max()};
    bool failSamplerCreation{false};

    Result<ShaderHandle> createShader(const ShaderDescription& data) override {
        if (data.byteCode == Bytes{'!'}) {
            return Error::unexpected(
                ErrorCode::deviceOperationFailed, "Shader creation failed"
            );
        }
        ShaderHandle handle{++m_shaderId};
        shaders.emplace(handle, data);
        return handle;
    }
    void destroyShader(ShaderHandle handle) override {
        events.push_back("destroy shader");
        shaders.erase(handle);
    }
    const ShaderDescription* getShaderDescription(
        ShaderHandle handle
    ) const override {
        const auto found = shaders.find(handle);
        return found == shaders.end() ? nullptr : &found->second;
    }
    Result<TextureHandle> createDepthTexture(
        const DepthTextureDescription&
    ) override {
        return TextureHandle{0};
    }
    Result<TextureHandle> createTexture(
        const TextureUploadData& data
    ) override {
        if (failTextureCreation) {
            return Error::unexpected(
                ErrorCode::deviceOperationFailed,
                "Injected texture creation failure"
            );
        }
        if (textures.size() >= textureLimit) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Texture table is full"
            );
        }
        if (data.width == 0) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid texture"
            );
        }
        TextureHandle handle{++m_textureId};
        textures.emplace(handle, data);
        return handle;
    }
    void destroyTexture(TextureHandle handle) override {
        events.push_back("destroy texture");
        textures.erase(handle);
    }
    Result<ShaderResourceKind> sampledTextureKind(
        TextureHandle handle
    ) const override {
        const auto texture = textures.find(handle);
        if (texture == textures.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Stale texture"
            );
        }
        return texture->second.shape == TextureShape::cube
                   ? ShaderResourceKind::colorCube
                   : ShaderResourceKind::colorTexture;
    }
    Result<GraphicsPipelineHandle> createGraphicsPipeline(
        const GraphicsPipelineDescription& description
    ) override {
        pipelineDescriptions.push_back(description);
        events.push_back("create pipeline");
        return GraphicsPipelineHandle{++pipelineCount};
    }
    void destroyGraphicsPipeline(GraphicsPipelineHandle handle) override {
        events.push_back("destroy pipeline " + std::to_string(handle.id));
    }
    Result<void> trySubmitFrame(RecordFrame record) override {
        if (std::exchange(busy, false)) {
            events.push_back("busy");
            return Error::unexpected(ErrorCode::tooManyFramesInFlight, "busy");
        }
        const auto r = record(recorder);
        if (r) {
            events.push_back("submit");
        }
        return r;
    }
    void waitIdle() override { events.push_back("idle"); }
    Result<void> validateResources(
        const ShaderResourceDependencies& dependencies
    ) const override {
        for (const auto texture : dependencies.textures) {
            if (not textures.contains(texture)) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument, "Stale texture"
                );
            }
        }
        for (const auto sampler : dependencies.samplers) {
            if (not samplers.contains(sampler)) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument, "Stale sampler"
                );
            }
        }
        return {};
    }
    Result<SurfaceHandle> attachSurface(
        std::shared_ptr<RenderSurfaceProvider>
    ) override {
        return SurfaceHandle{0};
    }
    bool hasSurface(SurfaceHandle handle) const override {
        return handle == SurfaceHandle{0} || handle == SurfaceHandle{1};
    }
    void destroySurface(SurfaceHandle) override {}
    Result<DeviceBufferHandle> createBuffer(
        const DeviceBufferDescription& description
    ) override {
        ++bufferAttempts;
        const bool indexBuffer =
            description.usage == DeviceBufferUsage::indexBuffer;
        if (indexBuffer && throwOnIndexBuffer) {
            throw std::bad_alloc{};
        }
        if (bufferAttempts == failBufferAttempt ||
            (indexBuffer ? failIndexBuffer : failVertexBuffer)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Injected buffer allocation failure"
            );
        }
        DeviceBufferHandle handle{++m_bufferId};
        buffers.emplace(handle, description);
        return handle;
    }
    void destroyBuffer(DeviceBufferHandle handle) override {
        events.push_back("destroy buffer");
        EXPECT_EQ(buffers.erase(handle), 1);
    }
    Result<SamplerHandle> createSampler(
        const SamplerDescription& description
    ) override {
        if (failSamplerCreation) {
            return Error::unexpected(
                ErrorCode::deviceOperationFailed,
                "Injected sampler creation failure"
            );
        }
        const bool supportedFilter =
            description.filter == TextureFilter::nearest ||
            description.filter == TextureFilter::linear;
        const bool supportedAddressMode =
            description.addressMode == TextureAddressMode::repeat ||
            description.addressMode == TextureAddressMode::clampToEdge;
        if (not supportedFilter || not supportedAddressMode) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid sampler"
            );
        }
        SamplerHandle handle{++m_samplerId};
        samplers.emplace(handle, description);
        return handle;
    }
    void destroySampler(SamplerHandle handle) override {
        events.push_back("destroy sampler");
        samplers.erase(handle);
    }

   private:
    u32 m_shaderId{0};
    u32 m_textureId{0};
    u32 m_samplerId{0};
    u32 m_bufferId{0};
};

class Assets : public testing::Test {
   protected:
    void SetUp() override {
        directory = std::filesystem::temp_directory_path() /
                    ("starlight-assets-" + kc::RandomEngine::get().uuid());
        ASSERT_TRUE(std::filesystem::create_directory(directory));
        cfg.paths.assets = kc::Path{directory.string()};
        writeShader('A');
        executor.start();
        assets = std::make_unique<AssetSystem>(cfg, proxy);
    }
    void TearDown() override {
        if (assets) {
            EXPECT_TRUE(assets->shutdown());
            assets.reset();
        }
        executor.stop();
        std::filesystem::remove_all(directory);
    }
    void writeShader(char byte) {
        std::ofstream(directory / "shader.bin", std::ios::binary).put(byte);
        std::ofstream(
            directory / "shader.bin.json"
        ) << R"({"entryPoints":[{"stage":"vertex","name":"vertexMain","parameters":[]}]})";
    }
    void writeSkyShader() {
        ASSERT_TRUE(
            kc::FileSystem{}.writeFile(
                kc::Path::join(cfg.paths.assets, "shader.bin.json"),
                test::skyboxShaderReflection
            )
        );
    }
    void publish() {
        ASSERT_TRUE(proxy.flushPendingFrames());
        ASSERT_TRUE(assets->update());
        ASSERT_TRUE(proxy.flushPendingFrames());
    }
    Config cfg;
    TestDevice device;
    Renderer renderer{cfg, device};
    RenderExecutor executor{renderer};
    RendererProxy proxy{executor.createSubmitter()};
    std::unique_ptr<AssetSystem> assets;
    std::filesystem::path directory;
};

GeometryData triangleGeometry() {
    return GeometryDataBuilder<Vertex3>{}
        .addVertex(Vec3f{0, 0, 0}, Vec3f{0, 0, 1})
        .addVertex(Vec3f{1, 0, 0}, Vec3f{0, 0, 1})
        .addVertex(Vec3f{0, 1, 0}, Vec3f{0, 0, 1})
        .addIndices({0, 1, 2})
        .build();
}

GeometryData quadGeometry() {
    return GeometryDataBuilder<Vertex3>{}
        .addVertex(Vec3f{-1, -1, 0}, Vec3f{0, 0, 1})
        .addVertex(Vec3f{1, -1, 0}, Vec3f{0, 0, 1})
        .addVertex(Vec3f{1, 1, 0}, Vec3f{0, 0, 1})
        .addVertex(Vec3f{-1, 1, 0}, Vec3f{0, 0, 1})
        .addIndices({0, 1, 2, 0, 2, 3})
        .build();
}

TEST(RendererProxy, ClosedAndExpiredQueuesRejectEveryOperation) {
    auto queue = std::make_shared<kc::ThreadSafeQueue<RendererCommand>>();
    RendererProxy proxy{RendererCommandSubmitter{queue}};
    queue->close();

    const auto rejects = [](const auto& result) {
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code(), ErrorCode::rendererCommandRejected);
    };
    const auto checkOperations = [&] {
        rejects(proxy.createPrimitive({}));
        rejects(proxy.createPrimitiveAsync({}));
        rejects(proxy.requestPrimitiveRelease({}));
        rejects(proxy.createShader({}));
        rejects(proxy.createShaderAsync({}));
        rejects(proxy.requestShaderRelease({}));
        rejects(proxy.createTexture({}));
        rejects(proxy.createTextureAsync({}));
        rejects(proxy.requestTextureRelease({}));
        rejects(proxy.createSampler({}));
        rejects(proxy.createSamplerAsync({}));
        rejects(proxy.requestSamplerRelease({}));
        rejects(proxy.attachSurface({}));
        rejects(proxy.detachSurface({}));
        rejects(proxy.submit({}));
        rejects(proxy.flushPendingFrames());
    };
    checkOperations();
    queue.reset();
    checkOperations();
}

TEST(RendererProxy, AsyncCreationOwnsPayloadAndWaitsForRenderThreadReply) {
    auto queue = std::make_shared<kc::ThreadSafeQueue<RendererCommand>>();
    RendererProxy proxy{RendererCommandSubmitter{queue}};
    ShaderDescription description{.byteCode = Bytes{'A'}};
    auto completion = proxy.createShaderAsync(description);
    ASSERT_TRUE(completion);
    description.byteCode.clear();
    EXPECT_EQ(
        completion->wait_for(std::chrono::seconds{0}),
        std::future_status::timeout
    );

    auto command = queue->tryPop();
    ASSERT_TRUE(command);
    auto& creation = std::get<RendererCreateShader>(*command);
    EXPECT_EQ(creation.description.byteCode, Bytes{'A'});
    creation.completion.set_value(ShaderHandle{42});
    auto shader = completion->get();
    ASSERT_TRUE(shader);
    EXPECT_EQ(*shader, ShaderHandle{42});
}

TEST(RendererProxy, SynchronousCallsReturnRenderThreadResults) {
    Config cfg;
    TestDevice device;
    Renderer renderer{cfg, device};
    RenderExecutor executor{renderer};
    RendererProxy proxy{executor.createSubmitter()};
    executor.start();

    auto shader = proxy.createShader({.byteCode = Bytes{'A'}});
    ASSERT_TRUE(shader);

    auto failedShader = proxy.createShader({.byteCode = Bytes{'!'}});
    ASSERT_FALSE(failedShader);
    EXPECT_EQ(failedShader.error().code(), ErrorCode::deviceOperationFailed);
    EXPECT_EQ(failedShader.error().message(), "Shader creation failed");

    auto failedTexture = proxy.createTexture({});
    ASSERT_FALSE(failedTexture);
    EXPECT_EQ(failedTexture.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(failedTexture.error().message(), "Invalid texture");

    EXPECT_TRUE(proxy.attachSurface({}));
    EXPECT_TRUE(proxy.submit({}));
    EXPECT_TRUE(proxy.requestShaderRelease(*shader));
    ASSERT_TRUE(proxy.flushPendingFrames());
    EXPECT_TRUE(device.shaders.empty());
}

TEST_F(Assets, InvalidMaterialParametersReachTheSubmissionReply) {
    const auto shader = proxy.createShader({
        .byteCode = Bytes{'A'},
        .uniforms = {{0, sizeof(u32), "surface"}},
    });
    ASSERT_TRUE(shader);
    const auto r = proxy.submit({
        .scene = {.drawGroups = {{.shader = *shader}}},
        .views = {{.target = SurfaceHandle{0}}},
    });
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(r.error().message(), "Missing shader parameter block: surface");
    ASSERT_TRUE(proxy.flushPendingFrames());
    EXPECT_TRUE(device.recorder.encoder.parameterBindings.empty());
    EXPECT_TRUE(proxy.requestShaderRelease(*shader));
}

TEST(ShaderLayout, RejectsInvalidUniformNamesBeforeDeviceCreation) {
    TestDevice device;
    Renderer renderer{{}, device};
    const ShaderUniform surface{0, sizeof(u32), "surface"};
    for (const auto& uniforms :
         {std::vector<ShaderUniform>{{0, sizeof(u32), ""}},
          std::vector<ShaderUniform>{surface, surface}}) {
        const auto shader = renderer.createShader(
            {.byteCode = Bytes{'A'}, .uniforms = uniforms}
        );
        ASSERT_FALSE(shader);
        EXPECT_EQ(shader.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_TRUE(device.shaders.empty());
    }
}

TEST_F(Assets, SharedMaterialsRetainAssetsThroughRequestPreparation) {
    std::ofstream(directory / "shader.bin.json") << R"({
        "entryPoints": [{"stage": "vertex", "name": "vertexMain", "parameters": []}],
        "globalScope": {"parameters": [{"name": "draw", "binding": {"index": 0},
            "type": {"kind": "constantBuffer", "elementVarLayout": {"type": {
                "sizes": [{"kind": "uniform", "value": 16}], "fields": []
            }}}}]}
    })";
    std::weak_ptr<const Material> weak;
    {
        auto shader = assets->loadShader("shader.bin");
        auto texture = assets->createTexture(*makeCheckerboard(4, 2));
        auto sampler = assets->createSampler({});
        const auto geometry = assets->createGeometry(triangleGeometry());
        ASSERT_TRUE(shader);
        ASSERT_TRUE(texture);
        ASSERT_TRUE(sampler);
        ASSERT_TRUE(geometry);
        publish();
        const auto primitive = geometry->handle();
        ASSERT_TRUE(primitive);
        auto material = MaterialBuilder{}
                            .withShader(*shader)
                            .withBaseColorTexture(*texture, *sampler)
                            .build();
        ASSERT_TRUE(material);
        weak = *material;
        RenderRequestBuilder builder;
        builder.addView({.target = SurfaceHandle{0}})
            .addDraw(
                {.material = *material,
                 .primitives = {{.primitive = *primitive}}}
            )
            .addDraw(
                {.material = *material,
                 .primitives = {{.primitive = *primitive}}}
            );
        shader = ShaderRef{};
        texture = TextureRef{};
        sampler = SamplerRef{};
        material->reset();
        publish();
        EXPECT_FALSE(weak.expired());
        EXPECT_EQ(device.shaders.size(), 1);
        EXPECT_EQ(device.textures.size(), 1);
        EXPECT_EQ(device.samplers.size(), 1);
        EXPECT_EQ(assets->shutdown().error().code(), ErrorCode::assetInUse);
        const auto request = builder.build();
        ASSERT_TRUE(request);
        ASSERT_EQ(request->scene.drawGroups.size(), 2);
        EXPECT_EQ(request->resources.textures.size(), 1);
        EXPECT_EQ(request->resources.samplers.size(), 1);
        for (const auto& item : request->scene.drawGroups) {
            EXPECT_EQ(
                item.sampledResources.textures, request->resources.textures
            );
            EXPECT_EQ(
                item.sampledResources.samplers, request->resources.samplers
            );
        }
        ASSERT_TRUE(proxy.submit(*request));
    }
    EXPECT_TRUE(weak.expired());
    publish();
    EXPECT_TRUE(device.shaders.empty());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.samplers.empty());
    EXPECT_EQ(device.recorder.encoder.parameterBindings.size(), 2);
}

TEST_F(Assets, RequestBuilderKeepsDrawCandidatesSeparateFromTheFrameUnion) {
    const auto shader = assets->loadShader("shader.bin");
    const auto image = makeCheckerboard(4, 2);
    ASSERT_TRUE(shader);
    ASSERT_TRUE(image);
    const auto first = assets->createTexture(*image);
    const auto second = assets->createTexture(*image);
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    publish();

    const auto firstHandle = first->handle();
    const auto secondHandle = second->handle();
    const auto material = MaterialBuilder{}.withShader(*shader).build();
    ASSERT_TRUE(firstHandle);
    ASSERT_TRUE(secondHandle);
    ASSERT_TRUE(material);
    RenderRequestBuilder builder;
    const ShaderParameters firstDraw{.resources = {.textures = {*firstHandle}}};
    const ShaderParameters secondDraw{
        .resources = {.textures = {*secondHandle}}
    };
    const auto request =
        builder.addView({.target = SurfaceHandle{0}})
            .addDraw({.material = *material, .parameters = firstDraw})
            .addDraw({.material = *material, .parameters = secondDraw})
            .build();
    ASSERT_TRUE(request);
    ASSERT_EQ(request->scene.drawGroups.size(), 2);
    EXPECT_EQ(
        request->resources.textures, (std::vector{*firstHandle, *secondHandle})
    );
    EXPECT_EQ(
        request->scene.drawGroups[0].sampledResources.textures,
        std::vector{*firstHandle}
    );
    EXPECT_EQ(
        request->scene.drawGroups[1].sampledResources.textures,
        std::vector{*secondHandle}
    );
    EXPECT_TRUE(proxy.submit(*request));
}

TEST_F(
    Assets, MaterialCreationChecksReadinessAndReplacementInvalidatesBindings
) {
    const auto expectPending = [](const auto& result) {
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code(), ErrorCode::assetNotReady);
    };
    const auto missingShader = MaterialBuilder{}.build();
    ASSERT_FALSE(missingShader);
    EXPECT_EQ(missingShader.error().code(), kc::ErrorCode::invalidArgument);
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    expectPending(MaterialBuilder{}.withShader(*shader).build());
    publish();
    auto texture = assets->createTexture(*makeCheckerboard(4, 2));
    auto sampler = assets->createSampler({});
    ASSERT_TRUE(texture);
    ASSERT_TRUE(sampler);
    expectPending(
        MaterialBuilder{}
            .withShader(*shader)
            .withBaseColorTexture(*texture, *sampler)
            .build()
    );
    publish();
    auto pendingSampler = assets->createSampler({});
    ASSERT_TRUE(pendingSampler);
    expectPending(
        MaterialBuilder{}
            .withShader(*shader)
            .withBaseColorTexture(*texture, *pendingSampler)
            .build()
    );
    publish();
    EXPECT_FALSE(
        MaterialBuilder{}
            .withShader(*shader)
            .withBaseColorTexture(TextureRef{}, *sampler)
            .build()
    );
    EXPECT_FALSE(
        MaterialBuilder{}
            .withShader(*shader)
            .withBaseColorTexture(*texture, SamplerRef{})
            .build()
    );
    MaterialBuilder builder;
    builder.withShader(*shader);
    builder.withBaseColorTexture(TextureRef{}, SamplerRef{})
        .withBaseColorTexture(*texture, *sampler);
    const auto material = builder.build();
    ASSERT_TRUE(material);
    ASSERT_EQ((*material)->parameters().blocks.size(), 1);
    const std::array<u32, 4> indices{
        texture->handle()->id, sampler->handle()->id, 0, 0
    };
    EXPECT_EQ(
        (*material)->parameters().blocks.front().bytes,
        ShaderParameterBlock::fromValue("draw", indices).bytes
    );
    RenderRequestBuilder requestBuilder;
    requestBuilder.addDraw({.material = *material});
    ASSERT_TRUE(texture->replace({}));
    publish();
    EXPECT_TRUE(requestBuilder.build());
    ASSERT_TRUE(texture->replace(*makeCheckerboard(8, 2)));
    EXPECT_TRUE(requestBuilder.build());
    publish();
    const auto stale = requestBuilder.build();
    ASSERT_FALSE(stale);
    EXPECT_EQ(
        stale.error().message(), "Rebuild material after asset replacement"
    );
    const auto rebuilt = builder.build();
    ASSERT_TRUE(rebuilt);
    EXPECT_EQ(
        (*rebuilt)->parameters().resources.textures.back(), *texture->handle()
    );
    const std::array<u32, 4> replacementIndices{
        texture->handle()->id, sampler->handle()->id, 0, 0
    };
    EXPECT_EQ(
        (*rebuilt)->parameters().blocks.front().bytes,
        ShaderParameterBlock::fromValue("draw", replacementIndices).bytes
    );
    EXPECT_TRUE(RenderRequestBuilder{}.addDraw({.material = *rebuilt}).build());
    EXPECT_FALSE(RenderRequestBuilder{}.addDraw({}).build());
}

TEST_F(Assets, BaseColorCanChangeBetweenMaterialBuilds) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();

    const Vec4f warm{1.0f, 0.30f, 0.15f, 1.0f};
    const Vec4f cool{0.15f, 0.55f, 1.0f, 1.0f};
    MaterialBuilder builder;
    builder.withShader(*shader);
    builder.addParameter("custom", u32{9});
    const auto first = builder.withBaseColor(warm).build();
    const auto second = builder.withBaseColor(cool).build();
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    const auto& firstBlocks = (*first)->parameters().blocks;
    const auto& secondBlocks = (*second)->parameters().blocks;
    ASSERT_EQ(firstBlocks.size(), 2);
    ASSERT_EQ(secondBlocks.size(), 2);
    EXPECT_EQ(firstBlocks[0].name, "custom");
    EXPECT_EQ(secondBlocks[0].bytes, firstBlocks[0].bytes);
    EXPECT_EQ(firstBlocks[1].name, "baseColor");
    EXPECT_EQ(secondBlocks[1].name, "baseColor");
    EXPECT_EQ(
        firstBlocks[1].bytes,
        ShaderParameterBlock::fromValue("baseColor", warm).bytes
    );
    EXPECT_EQ(
        secondBlocks[1].bytes,
        ShaderParameterBlock::fromValue("baseColor", cool).bytes
    );
}

TEST_F(Assets, MaterialAndRequestSnapshotsOwnTheirParameterBytes) {
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    auto block = ShaderParameterBlock::fromValue("surface", u32{3});
    MaterialBuilder builder;
    builder.withShader(*shader);
    builder.addParameter(block);
    const auto first = builder.build();
    ASSERT_TRUE(first);
    block.bytes.clear();
    builder.addParameter("extra", u32{9});
    const auto second = builder.build();
    ASSERT_TRUE(second);
    EXPECT_EQ((*first)->parameters().blocks.size(), 1);
    EXPECT_EQ((*second)->parameters().blocks.size(), 2);
    PrimitiveBatchDraw draw{
        .material = *first,
        .parameters = {
            .blocks = {
                ShaderParameterBlock::fromValue("transform", Mat4f{1.0f})
            }
        }
    };
    RenderView view{
        .target = SurfaceHandle{0},
        .parameters = {ShaderParameterBlock::fromValue("view", u32{1})}
    };
    RenderRequestBuilder requests;
    requests.addView(view).addDraw(draw);
    draw.parameters.blocks.clear();
    view.parameters.clear();
    const auto snapshot = requests.build();
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(snapshot->scene.drawGroups.front().parameters.size(), 2);
    EXPECT_EQ(
        snapshot->scene.drawGroups.front().parameters.front().bytes,
        ShaderParameterBlock::fromValue("surface", u32{3}).bytes
    );
    EXPECT_EQ(snapshot->views.front().parameters.size(), 1);
}

TEST_F(Assets, MeshDrawsRetainSharedGeometryAndMaterials) {
    std::weak_ptr<const Mesh> weak;
    {
        auto shader = assets->loadShader("shader.bin");
        auto geometry = assets->createGeometry(quadGeometry());
        ASSERT_TRUE(shader);
        ASSERT_TRUE(geometry);
        publish();
        auto left =
            MaterialBuilder{}.withShader(*shader).withShadowCasting().build();
        auto right = MaterialBuilder{}.withShader(*shader).build();
        ASSERT_TRUE(left);
        ASSERT_TRUE(right);
        auto mesh = Mesh::create({
            {.geometry = *geometry,
             .indexRange = IndexRange{0, 3},
             .material = *left},
            {.geometry = *geometry,
             .indexRange = IndexRange{3, 3},
             .material = *right},
        });
        ASSERT_TRUE(mesh);
        weak = *mesh;
        const auto primitive = geometry->handle();
        ASSERT_TRUE(primitive);
        RenderRequestBuilder builder;
        builder.addView({.target = SurfaceHandle{0}})
            .addMesh({.mesh = *mesh})
            .addDraw({.material = *left})
            .addMesh({.mesh = *mesh});
        shader = ShaderRef{};
        geometry = GeometryRef{};
        left->reset();
        right->reset();
        mesh->reset();
        publish();
        EXPECT_FALSE(weak.expired());
        EXPECT_EQ(device.buffers.size(), 2);
        EXPECT_EQ(assets->shutdown().error().code(), ErrorCode::assetInUse);
        const auto request = builder.build();
        ASSERT_TRUE(request);
        ASSERT_EQ(request->scene.drawGroups.size(), 5);
        EXPECT_TRUE(request->scene.drawGroups[2].primitives.empty());
        EXPECT_TRUE(request->scene.drawGroups[2].castsShadows);
        for (const auto i : {0, 1, 3, 4}) {
            const auto& item = request->scene.drawGroups[i];
            const auto& draws = item.primitives;
            ASSERT_EQ(draws.size(), 1);
            EXPECT_EQ(draws.front().primitive, *primitive);
            const bool firstPart = i == 0 || i == 3;
            EXPECT_EQ(item.castsShadows, firstPart);
            EXPECT_EQ(
                draws.front().indexRange,
                (IndexRange{firstPart ? u32{0} : u32{3}, 3})
            );
        }
        ASSERT_TRUE(proxy.submit(*request));
    }
    EXPECT_TRUE(weak.expired());
    publish();
    EXPECT_TRUE(device.buffers.empty());
    EXPECT_TRUE(device.shaders.empty());
    EXPECT_EQ(device.recorder.encoder.indexedDraws.size(), 4);
}

TEST_F(Assets, MeshPreparationCopiesPerInstanceParametersAndResolvesEachPart) {
    auto shader = assets->loadShader("shader.bin");
    auto firstGeometry = assets->createGeometry(quadGeometry());
    auto secondGeometry = assets->createGeometry(triangleGeometry());
    ASSERT_TRUE(shader);
    ASSERT_TRUE(firstGeometry);
    ASSERT_TRUE(secondGeometry);
    publish();
    const auto material = MaterialBuilder{}.withShader(*shader).build();
    ASSERT_TRUE(material);
    std::vector<MeshPart> parts{
        {.geometry = *firstGeometry,
         .indexRange = IndexRange{3, 3},
         .material = *material},
        {.geometry = *secondGeometry, .material = *material},
    };
    const auto mesh = Mesh::create(parts);
    ASSERT_TRUE(mesh);
    parts.clear();
    MeshDraw draw{
        .mesh = *mesh,
        .parameters = {
            .blocks = {ShaderParameterBlock::fromValue("instance", u32{3})}
        },
    };
    RenderRequestBuilder builder;
    builder.addMesh(draw);
    draw.parameters.blocks.front() =
        ShaderParameterBlock::fromValue("instance", u32{9});
    builder.addMesh(draw);
    draw.parameters.blocks.clear();
    const auto request = builder.build();
    ASSERT_TRUE(request);
    ASSERT_EQ(request->scene.drawGroups.size(), 4);
    for (size_t i = 0; i < request->scene.drawGroups.size(); ++i) {
        const auto& item = request->scene.drawGroups[i];
        ASSERT_EQ(item.primitives.size(), 1);
        EXPECT_EQ(
            item.primitives.front().primitive,
            *(i % 2 == 0 ? firstGeometry->handle() : secondGeometry->handle())
        );
        ASSERT_EQ(item.parameters.size(), 1);
        EXPECT_EQ(
            item.parameters.front().bytes,
            ShaderParameterBlock::fromValue("instance", i < 2 ? u32{3} : u32{9})
                .bytes
        );
    }
    ASSERT_TRUE(shader->reload());
    publish();
    EXPECT_FALSE(builder.build());
    EXPECT_EQ(
        request->scene.drawGroups.front().parameters.front().bytes,
        ShaderParameterBlock::fromValue("instance", u32{3}).bytes
    );
}

TEST_F(Assets, MeshCreationRejectsEmptyPartsMissingAssetsAndPendingGeometry) {
    EXPECT_FALSE(Mesh::create({}));
    EXPECT_FALSE(RenderRequestBuilder{}.addMesh({}).build());
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    const auto material = MaterialBuilder{}.withShader(*shader).build();
    ASSERT_TRUE(material);
    EXPECT_FALSE(Mesh::create({{.material = *material}}));
    auto geometry = assets->createGeometry(triangleGeometry());
    ASSERT_TRUE(geometry);
    const auto pending =
        Mesh::create({{.geometry = *geometry, .material = *material}});
    ASSERT_FALSE(pending);
    EXPECT_EQ(pending.error().code(), ErrorCode::assetNotReady);
    publish();
    EXPECT_FALSE(Mesh::create({{.geometry = *geometry}}));
    const auto mesh = Mesh::create({
        {.geometry = *geometry,
         .indexRange = IndexRange{0, 6},
         .material = *material},
    });
    ASSERT_TRUE(mesh);
    const auto request = RenderRequestBuilder{}
                             .addView({.target = SurfaceHandle{0}})
                             .addMesh({.mesh = *mesh})
                             .build();
    ASSERT_TRUE(request);
    const auto r = proxy.submit(*request);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
}

TEST_F(Assets, CreatesASingleRootModelFromPublishedGeometryAndMaterial) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    const auto material = MaterialBuilder{}.withShader(*shader).build();
    ASSERT_TRUE(material);
    const auto geometry = assets->createGeometry(quadGeometry());
    ASSERT_TRUE(geometry);

    const auto pending = Model::fromGeometry(*geometry, *material);
    ASSERT_FALSE(pending);
    EXPECT_EQ(pending.error().code(), ErrorCode::assetNotReady);

    publish();
    EXPECT_FALSE(Model::fromGeometry(*geometry, {}));
    const auto model = Model::fromGeometry(*geometry, *material, "floor");
    ASSERT_TRUE(model);
    ASSERT_EQ((*model)->nodes().size(), 1);
    const auto& root = (*model)->nodes().front();
    EXPECT_EQ(root.name, "floor");
    EXPECT_FALSE(root.parent);
    EXPECT_EQ(root.localToParent, Mat4f{1.0f});
    ASSERT_TRUE(root.mesh);
    ASSERT_EQ(root.mesh->parts().size(), 1);
    const auto& part = root.mesh->parts().front();
    EXPECT_EQ(part.geometry, *geometry);
    EXPECT_EQ(part.material, *material);
    EXPECT_FALSE(part.indexRange);
}

TEST(GltfTangents, SplitsMirroredCornersAndRespectsExpandedBudget) {
    const Vec3f n{0, 0, 1};
    const std::array<Vertex3, 4> vertices{{
        {{0, 0, 0}, n, {0, 0}},
        {{1, 0, 0}, n, {1, 0}},
        {{0, 1, 0}, n, {0, 1}},
        {{-1, 0, 0}, n, {1, 0}},
    }};
    const std::array<u32, 6> triangles{0, 1, 2, 0, 2, 3};
    constexpr auto bytes = 6 * sizeof(Vertex3) + sizeof(triangles);
    const auto geometry = GltfTangents::generate(vertices, triangles, bytes);
    ASSERT_TRUE(geometry);
    ASSERT_EQ(geometry->vertexCount, 6);
    std::array<Vertex3, 6> output;
    ASSERT_GE(geometry->vertexData.size(), sizeof(output));
    std::memcpy(output.data(), geometry->vertexData.data(), sizeof(output));
    EXPECT_EQ(output[0].tangent, Vec4f(1, 0, 0, 1));
    EXPECT_EQ(output[3].tangent, Vec4f(-1, 0, 0, -1));

    const auto overBudget =
        GltfTangents::generate(vertices, triangles, bytes - 1);
    ASSERT_FALSE(overBudget);
    EXPECT_EQ(overBudget.error().code(), kc::ErrorCode::invalidArgument);

    auto collapsed = vertices;
    for (auto& vertex : collapsed) {
        vertex.texCoord = Vec2f{0};
    }
    const auto flat = GltfTangents::generate(collapsed, triangles, bytes);
    ASSERT_TRUE(flat);
    Vertex3 fallback;
    ASSERT_GE(flat->vertexData.size(), sizeof(fallback));
    std::memcpy(&fallback, flat->vertexData.data(), sizeof(fallback));
    EXPECT_EQ(fallback.tangent, Vec4f(0.0f));
}

class GlbModels : public Assets {
   protected:
    void writeMappedShader() {
        auto reflection = kc::Json::parse(R"({
            "entryPoints": [{"stage":"vertex","name":"vertexMain","parameters":[]}],
            "globalScope":{"parameters":[]}
        })");

        auto& blocks = reflection["globalScope"]["parameters"];
        for (const auto* name :
             {"surfaceMaps", "normalMap", "metallicRoughnessMap",
              "emissiveMap"}) {
            auto uniform = kc::Json::parse(R"({
                "type":{"kind":"constantBuffer","elementVarLayout":{"type":{
                    "sizes":[{"kind":"uniform","value":16}],"fields":[]
                }}}
            })");
            uniform["name"] = name;
            uniform["binding"]["index"] = blocks.size();
            blocks.push_back(std::move(uniform));
        }

        ASSERT_TRUE(
            kc::FileSystem{}.writeFile(
                kc::Path::join(cfg.paths.assets, "shader.bin.json"),
                reflection.dump()
            )
        );
    }

    static kc::Json document() {
        return kc::Json::parse(R"({
            "asset": {"version": "2.0"},
            "scene": 1,
            "scenes": [{"nodes": [1]}, {"nodes": [2, 3]}],
            "nodes": [
                {"name": "part", "mesh": 0, "translation": [0, 2, 0]},
                {"name": "unselected", "mesh": 1},
                {"name": "group", "children": [0], "translation": [3, 0, 0],
                 "rotation": [0, 0, 0.70710678, 0.70710678], "scale": [2, 1, 1]},
                {"name": "part", "mesh": 0, "matrix": [
                    1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,4,1
                ]}
            ],
            "meshes": [
                {"primitives": [
                    {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                     "indices": 3},
                    {"attributes": {"POSITION": 0, "NORMAL": 1}}
                ]},
                {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}}]}
            ],
            "buffers": [{"byteLength": 87}],
            "bufferViews": [
                {"buffer": 0, "byteLength": 72, "byteStride": 24},
                {"buffer": 0, "byteOffset": 72, "byteLength": 12, "byteStride": 4},
                {"buffer": 0, "byteOffset": 84, "byteLength": 3}
            ],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                 "min": [0,0,0], "max": [1,1,0]},
                {"bufferView": 0, "byteOffset": 12, "componentType": 5126,
                 "count": 3, "type": "VEC3"},
                {"bufferView": 1, "componentType": 5121, "normalized": true,
                 "count": 3, "type": "VEC2"},
                {"bufferView": 2, "componentType": 5121, "count": 3, "type": "SCALAR"}
            ]
        })");
    }

    static Bytes geometryBytes(u8 lastIndex = 0) {
        const std::array<f32, 18> vertices{0, 0, 0, 0, 0, 1, 1, 0, 0,
                                           0, 0, 1, 0, 1, 0, 0, 0, 1};
        const std::array<Byte, 16> uvAndIndices{
            0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 2, 1, lastIndex, 0
        };
        Bytes bytes;
        bytes.reserve(sizeof(vertices) + uvAndIndices.size());
        for (const auto value : vertices) {
            const auto word = std::bit_cast<u32>(value);
            for (u32 i = 0; i < sizeof(word); ++i) {
                bytes.push_back(static_cast<Byte>(word >> (8 * i)));
            }
        }
        bytes.append_range(uvAndIndices);
        return bytes;
    }

    void writeGlb(
        const kc::Json& doc, u8 lastIndex = 0, bool truncated = false,
        CBytesView images = {}
    ) {
        auto json = doc.dump();
        json.resize((json.size() + 3) & ~u64{3}, ' ');
        std::ofstream file(directory / "model.glb", std::ios::binary);
        const auto writeWord = [&](u32 value) {
            std::array<char, 4> bytes{};
            for (u32 i = 0; i < bytes.size(); ++i) {
                bytes[i] = static_cast<char>(value >> (8 * i));
            }
            file.write(bytes.data(), bytes.size());
        };
        const auto geometry = geometryBytes(lastIndex);
        const u32 imagePadding = (4 - images.size() % 4) % 4;
        const u32 binarySize = geometry.size() + images.size() + imagePadding;
        file.write("glTF", 4);
        writeWord(2);
        writeWord(28 + json.size() + binarySize);
        writeWord(json.size());
        file.write("JSON", 4);
        file.write(json.data(), json.size());
        writeWord(binarySize);
        file.write("BIN\0", 4);
        file.write(
            reinterpret_cast<const char*>(geometry.data()),
            geometry.size() - unsigned(truncated)
        );
        if (not images.empty()) {
            file.write(
                reinterpret_cast<const char*>(images.data()), images.size()
            );
            const std::array<char, 3> padding{};
            file.write(padding.data(), imagePadding);
        }
        ASSERT_TRUE(file);
    }

    static kc::Json texturedDocument() {
        auto doc = document();
        doc["materials"] = kc::Json::parse(R"([
            {"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}},
            {"pbrMetallicRoughness":{"baseColorTexture":{"index":1}}},
            {"pbrMetallicRoughness":{"baseColorTexture":{"index":2}}}
        ])");
        doc["textures"] = kc::Json::parse(R"([
            {"source":0}, {"source":0,"sampler":0}, {"source":1,"sampler":1}
        ])");
        doc["samplers"] = kc::Json::parse(R"([
            {"magFilter":9728,"minFilter":9984,"wrapS":33071,"wrapT":33071},
            {"magFilter":9729,"minFilter":9987}
        ])");
        doc["images"] = kc::Json::parse(R"([
            {"bufferView":3,"mimeType":"image/png"},
            {"bufferView":4,"mimeType":"image/jpeg"}
        ])");
        constexpr u32 pngOffset = 88;
        constexpr u32 pngEnd = pngOffset + test::baseColorPng.size();
        constexpr u32 jpegOffset = (pngEnd + 3) & ~u32{3};
        doc["bufferViews"].push_back({
            {"buffer", 0},
            {"byteOffset", pngOffset},
            {"byteLength", test::baseColorPng.size()},
        });
        doc["bufferViews"].push_back({
            {"buffer", 0},
            {"byteOffset", jpegOffset},
            {"byteLength", test::baseColorJpeg.size()},
        });
        doc["buffers"][0]["byteLength"] =
            jpegOffset + test::baseColorJpeg.size();

        auto& primitives = doc["meshes"][0]["primitives"];
        const auto textured = primitives.front();
        const auto factorOnly = primitives.back();
        primitives.clear();
        for (u32 slot = 0; slot < 3; ++slot) {
            auto part = textured;
            part["material"] = slot;
            primitives.push_back(std::move(part));
        }
        primitives.push_back(factorOnly);
        return doc;
    }

    static Bytes embeddedImages() {
        Bytes images(test::baseColorPng.begin(), test::baseColorPng.end());
        images.resize((images.size() + 3) & ~u64{3});
        images.append_range(test::baseColorJpeg);
        return images;
    }

    void writeTexturedGlb(const kc::Json& doc) {
        writeGlb(doc, 0, false, embeddedImages());
    }

    void writeGlbWithTangents(const Str& accessorType) {
        auto doc = texturedDocument();
        doc["materials"][0]["normalTexture"] = {{"index", 1}};
        auto payload = embeddedImages();
        payload.resize((payload.size() + 3) & ~u64{3});

        const auto offset = geometryBytes().size() + payload.size();
        const std::array<Vec4f, 3> authoredTangents{
            Vec4f{0, 1, 0, -1}, Vec4f{0, 1, 0, -1}, Vec4f{0, 1, 0, -1}
        };
        const auto bytes = std::as_bytes(std::span{authoredTangents});
        payload.resize(payload.size() + bytes.size());
        std::memcpy(
            payload.data() + payload.size() - bytes.size(), bytes.data(),
            bytes.size()
        );

        doc["buffers"][0]["byteLength"] = offset + bytes.size();
        doc["bufferViews"].push_back(
            {{"buffer", 0},
             {"byteOffset", offset},
             {"byteLength", bytes.size()}}
        );
        doc["accessors"].push_back(
            {{"bufferView", 5},
             {"componentType", 5126},
             {"type", accessorType},
             {"count", 3}}
        );
        doc["meshes"][0]["primitives"][0]["attributes"]["TANGENT"] = 4;

        writeGlb(doc, 0, false, payload);
    }

    Result<MaterialRef> makeMaterial() {
        const auto shader = assets->loadShader("shader.bin");
        if (not shader) {
            return Error::unexpected(shader.error());
        }
        if (const auto r = assets->waitForPending(); not r) {
            return Error::unexpected(r.error());
        }
        return MaterialBuilder{}.withShader(*shader).build();
    }
};

TEST_F(Assets, SavesLiveSceneAcrossAssetSystemLifetimes) {
    const kc::Path path{(directory / "roundtrip.scene").string()};
    Mat4f matrix{1.0f};
    matrix[1][0] = 0.23456789f;
    matrix[3][2] = -8.0f;
    const TransformValues authored{
        .rotationDegrees = {450, 13.123456f, 0}, .scale = {-2, 1, 3}
    };
    DiffuseIrradiance irradiance;
    irradiance.coefficients[8] = {0.1f, 0.2f, 0.3f};
    {
        Scene scene;
        SceneSerializer serializer{*assets};
        ASSERT_TRUE(SceneSerializer::save(scene, path));
        auto empty = serializer.load(path);
        ASSERT_TRUE(empty);
        EXPECT_TRUE((*empty)->entitiesWith<>().empty());
        auto batch = SceneResourceLoader{*assets}.load(
            {{"shared",
              PrimitiveResource{
                  .shape = PrimitiveShape::cube,
                  .name = "cube",
                  .shader = "shader.bin"
              }}},
            scene.resources()
        );
        ASSERT_TRUE(batch) << batch.error().message();
        ASSERT_TRUE(scene.addResources(std::move(*batch)));
        const auto model = scene.resources().model("shared");
        ASSERT_TRUE(model);
        ASSERT_TRUE(scene.createEntity());
        const auto entity = scene.addModel(*model, matrix);
        ASSERT_TRUE(entity);
        ASSERT_TRUE(entity->add<Name>("Lamp"));
        ASSERT_TRUE(entity->add<Tag<Str>>("target"));
        ASSERT_TRUE(entity->set(
            BoundingBoxComponent{CustomBounds{{1, 0, 0}, {2, 3, 4}}}
        ));
        ASSERT_TRUE(entity->add<PointLightComponent>(PointLightComponent{
            .color = {0.8f, 0.7f, 0.1f},
            .intensity = 4,
            .range = 6,
            .castsShadows = false
        }));
        const auto second = scene.addModel(*model);
        ASSERT_TRUE(second);
        const auto transform = Transform::fromValues(authored);
        ASSERT_TRUE(transform);
        ASSERT_TRUE(second->set(*transform));
        auto angles = DirectionalLightValues::fromLight(
            {.directionTo = {0, 3, 0}, .intensity = 3}
        );
        ASSERT_TRUE(angles.setAnglesDegrees(73.123456f, 90));
        const auto directional = scene.createEntity();
        ASSERT_TRUE(directional);
        ASSERT_TRUE(directional->add<DirectionalLightComponent>(angles));
        ASSERT_TRUE(scene.setDiffuseIrradiance(irradiance));
        ASSERT_TRUE(SceneSerializer::save(scene, path));
    }
    ASSERT_TRUE(assets->shutdown());
    assets = std::make_unique<AssetSystem>(cfg, proxy);
    SceneSerializer serializer{*assets};
    auto loaded = serializer.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();
    auto& scene = **loaded;
    const auto entities = scene.entitiesWith<>();
    ASSERT_EQ(entities.size(), 4u);
    EXPECT_EQ(entities[0].componentTypes(), std::vector<std::type_index>{});
    EXPECT_EQ(entities[1].get<Transform>().entityToWorld(), matrix);
    EXPECT_EQ(entities[2].get<Transform>().authoredValues(), authored);
    EXPECT_FLOAT_EQ(
        entities[3].get<DirectionalLightComponent>().values().azimuthDegrees(),
        73.123456f
    );
    EXPECT_EQ(
        entities[1].get<ModelComponent>().model,
        entities[2].get<ModelComponent>().model
    );
    EXPECT_EQ(entities[1].get<Name>().get(), "Lamp");
    EXPECT_EQ(
        entities[1].get<BoundingBoxComponent>(),
        (BoundingBoxComponent{CustomBounds{{1, 0, 0}, {2, 3, 4}}})
    );
    EXPECT_TRUE(
        std::holds_alternative<ModelBounds>(
            entities[2].get<BoundingBoxComponent>().source
        )
    );
    EXPECT_EQ(entities[1].get<Tag<Str>>().get(), "target");
    const auto& light = entities[1].get<PointLightComponent>();
    EXPECT_FALSE(light.castsShadows);
    EXPECT_EQ(light.color, Vec3f(0.8f, 0.7f, 0.1f));
    EXPECT_EQ(light.intensity, 4);
    EXPECT_EQ(light.range, 6);
    EXPECT_EQ(
        entities[3].get<DirectionalLightComponent>().light()->intensity, 3
    );
    EXPECT_EQ(scene.diffuseIrradiance().coefficients, irradiance.coefficients);

    auto moved = matrix;
    moved[3].x = 4.0f;
    ASSERT_TRUE(entities[1].set(Transform{moved}));
    ASSERT_TRUE(entities[1].set(Name{"Renamed Lamp"}));
    ASSERT_TRUE(entities[1].remove<PointLightComponent>());
    ASSERT_TRUE(entities[2].destroy());
    ASSERT_TRUE(SceneSerializer::save(scene, path));

    auto reopened = serializer.load(path);
    ASSERT_TRUE(reopened);
    EXPECT_EQ((*reopened)->entitiesWith<>().size(), 3u);
    EXPECT_TRUE((*reopened)->entitiesWith<PointLightComponent>().empty());
    const auto tagged = (*reopened)->entitiesWith<Tag<Str>>();
    ASSERT_EQ(tagged.size(), 1u);
    EXPECT_EQ(tagged.front().get<Tag<Str>>().get(), "target");
    EXPECT_EQ(tagged.front().get<Name>().get(), "Renamed Lamp");
    EXPECT_EQ(tagged.front().get<Transform>().entityToWorld(), moved);
}

TEST_F(
    Assets, SceneLoadingRequiresTheAssetThreadWhileSavingRequiresTheSceneThread
) {
    const kc::Path input{(directory / "empty.scene").string()};
    const kc::Path output{(directory / "worker.scene").string()};
    const SceneSerializer serializer{*assets};
    const Scene empty;
    ASSERT_TRUE(SceneSerializer::save(empty, input));

    std::jthread worker([&] {
        const auto loaded = serializer.load(input);
        ASSERT_FALSE(loaded);
        EXPECT_EQ(loaded.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_TRUE(loaded.error().message().contains("engine thread"));

        const auto saved = SceneSerializer::save(empty, output);
        ASSERT_FALSE(saved);
        EXPECT_EQ(saved.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_TRUE(saved.error().message().contains("engine thread"));
        EXPECT_FALSE(kc::FileSystem{}.exists(output));

        const Scene workerScene;
        EXPECT_TRUE(SceneSerializer::save(workerScene, output));
    });
    worker.join();
    EXPECT_TRUE(serializer.load(output));
    EXPECT_TRUE(serializer.load(input));
}

TEST_F(Assets, RejectsInvalidScenesWithContextAndPreservesSavedState) {
    Scene scene;
    SceneSerializer serializer{*assets};
    const kc::Path path{(directory / "scene.scene").string()};
    const kc::Path wrong{path + ".other"};
    const kc::FileSystem fs;
    ASSERT_TRUE(fs.writeFile(wrong, "keep"));
    const auto unsupportedInput = serializer.load(wrong);
    ASSERT_FALSE(unsupportedInput);
    EXPECT_EQ(unsupportedInput.error().code(), kc::ErrorCode::invalidArgument);
    const auto unsupportedOutput = SceneSerializer::save(scene, wrong);
    ASSERT_FALSE(unsupportedOutput);
    EXPECT_EQ(unsupportedOutput.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(fs.readFile(wrong), Str{"keep"});
    ASSERT_TRUE(SceneSerializer::save(scene, path));
    struct Custom {};
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Custom>());
    const auto unsupported = SceneSerializer::save(scene, path);
    ASSERT_FALSE(unsupported);
    EXPECT_EQ(unsupported.error().code(), kc::ErrorCode::invalidArgument);
    auto previous = serializer.load(path);
    ASSERT_TRUE(previous);
    EXPECT_TRUE((*previous)->entitiesWith<>().empty());
    ASSERT_TRUE(entity->remove<Custom>());
    auto model = Model::create({{.name = "unknown"}});
    ASSERT_TRUE(model);
    ASSERT_TRUE(scene.addModel(*model));
    const auto unsavable = SceneSerializer::save(scene, path);
    ASSERT_FALSE(unsavable);
    EXPECT_EQ(unsavable.error().code(), kc::ErrorCode::invalidArgument);

    struct InvalidScene {
        Str bytes;
        Str detail;
        kc::ErrorCode code{kc::ErrorCode::invalidArgument};
    };
    const InvalidScene invalid[] = {
        {"binary", "JSON", kc::ErrorCode::jsonParsingError},
        {R"({"name":"unrelated"})", "name"},
        {R"({"version":3,"entities":[]})", "version"},
        {R"({"version":1,"entities":[{"components":{"unknown":true}}]})",
         "unknown"},
        {R"({"version":1,"entities":[{"components":{"model":"none"}}]})",
         "none"},
        {R"({"version":1,"entities":[{"components":{"transform":{"entityToWorld":[1]}}}]})",
         "entityToWorld"},
        {R"({"version":1,"entities":[{"components":{"directionalLight":{"directionTo":[1,0,0],"intensity":1e100}}}]})",
         "intensity"},
        {R"({"version":1,"entities":[{"components":{"directionalLight":{"directionTo":[0,0,0],"intensity":1}}}]})",
         "directionalLight"},
        {R"({"version":1,"entities":[{"components":{"pointLight":{"color":[1,null,1]}}}]})",
         "scene/entities/0/components/pointLight/color/1"},
        {R"({"version":1,"entities":[],"resources":{"bad":{"kind":"gltf","path":"missing.glb","shader":"shader.bin"}}})",
         "bad", kc::ErrorCode::fileNotFound}
    };
    for (const auto& [bytes, detail, code] : invalid) {
        ASSERT_TRUE(fs.writeFile(path, bytes));
        const auto result = serializer.load(path);
        ASSERT_FALSE(result) << bytes;
        EXPECT_EQ(result.error().code(), code) << result.error().message();
        EXPECT_TRUE(result.error().message().contains(path.str()));
        EXPECT_TRUE(result.error().message().contains(detail))
            << result.error().message();
        EXPECT_EQ(scene.entitiesWith<>().size(), 2u);
    }
}

TEST_F(GlbModels, ResolvesSharedGuidAfterRelocationAndRejectsBadReferences) {
    writeGlb(document());
    const kc::FileSystem files;
    const kc::Path root{directory.string()};
    auto path = kc::Path::join(root, "model.glb");
    const auto id = AssetGuid::parse("a842fbce753c4db9b098675ef341bc32");
    ASSERT_TRUE(id);
    int calls = 0;
    const AssetLookup lookup = [&](const AssetGuid& guid,
                                   AssetKind expected) -> Result<kc::Path> {
        ++calls;
        EXPECT_EQ(expected, AssetKind::model);
        if (guid != *id) {
            return Error::unexpected(
                kc::ErrorCode::fileNotFound, "Unknown asset {}", guid.text()
            );
        }
        return path;
    };

    Scene scene;
    ModelAssetResource source{*id, "shader.bin"};
    SceneResourceLoader loader{*assets, lookup};
    auto batch = loader.load({{"car", source}}, scene.resources());
    ASSERT_TRUE(batch) << batch.error().message();
    const auto staged = batch->model("car");
    ASSERT_TRUE(staged);
    EXPECT_FALSE(scene.resources().findModel(*id));
    auto duplicate = loader.load({{"duplicate", source}}, scene.resources());
    ASSERT_TRUE(duplicate);
    ASSERT_TRUE(scene.addResources(std::move(*batch)));

    const auto rejected = scene.addResources(std::move(*duplicate));
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(scene.resources().model("duplicate"));

    const auto model = scene.resources().model("car");
    ASSERT_TRUE(model);
    EXPECT_EQ(scene.resources().findModel(*id), *model);
    EXPECT_EQ(*staged, *model);
    ASSERT_TRUE(scene.addModel(*model));
    ASSERT_TRUE(scene.addModel(*model));
    EXPECT_FALSE(loader.load({{"duplicate", source}}, scene.resources()));
    EXPECT_EQ(calls, 2);

    SceneSerializer serializer{*assets, lookup};
    const auto output = kc::Path::join(root, "result.scene");
    ASSERT_TRUE(SceneSerializer::save(scene, output));
    const auto bytes = files.readFile(output);
    ASSERT_TRUE(bytes);
    auto json = kc::Json::parse(*bytes);
    EXPECT_EQ(json["resources"]["car"]["guid"], id->text());
    EXPECT_FALSE(json.dump().contains("model.glb"));

    const auto moved = kc::Path::join(root, "moved.glb");
    ASSERT_TRUE(files.rename(path, moved));
    path = moved;
    EXPECT_FALSE(SceneSerializer{*assets}.load(output));
    auto loaded = serializer.load(output);
    ASSERT_TRUE(loaded) << loaded.error().message();
    EXPECT_EQ(calls, 3);
    auto entities = (*loaded)->entitiesWith<ModelComponent>();
    ASSERT_EQ(entities.size(), 2u);
    EXPECT_EQ(
        entities[0].get<ModelComponent>().model,
        entities[1].get<ModelComponent>().model
    );

    const auto other = AssetGuid::parse("b842fbce753c4db9b098675ef341bc32");
    ASSERT_TRUE(other);
    EXPECT_FALSE(loader.load(
        {{"missing", ModelAssetResource{*other, "shader.bin"}}},
        scene.resources()
    ));
    EXPECT_EQ(*scene.resources().model("car"), *model);
    EXPECT_FALSE(scene.resources().model("missing"));

    json["resources"]["car"]["path"] = "model.glb";
    ASSERT_TRUE(files.writeFile(output, json.dump()));
    EXPECT_FALSE(serializer.load(output));
    json["resources"]["car"].erase("path");
    json["resources"]["car"]["guid"] = "bad";
    ASSERT_TRUE(files.writeFile(output, json.dump()));
    EXPECT_FALSE(serializer.load(output));
}

TEST_F(GlbModels, PublishesAndRestoresSharedSceneResources) {
    writeGlb(document());
    Scene scene;
    SceneResourceLoader loader{*assets};
    auto batch = loader.load(
        {
            {"attachment",
             AttachmentResource{"source", "group", "lens", "extra"}},
            {"source", GltfResource{"model.glb", "shader.bin"}},
            {"lens",
             PrimitiveResource{
                 .shape = PrimitiveShape::cube,
                 .name = "lens",
                 .shader = "shader.bin"
             }},
        },
        scene.resources()
    );
    ASSERT_TRUE(batch) << batch.error().message();
    ASSERT_TRUE(scene.addResources(std::move(*batch)));

    const auto attachment = scene.resources().model("attachment");
    ASSERT_TRUE(attachment);
    ASSERT_TRUE(scene.addModel(*attachment));
    const kc::Path path{(directory / "shared-resources.scene").string()};
    const SceneSerializer serializer{*assets};
    ASSERT_TRUE(SceneSerializer::save(scene, path));
    const auto loaded = serializer.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();

    auto& restored = **loaded;
    const auto& resources = restored.resources();
    const auto model = resources.model("attachment");
    const auto lens = resources.model("lens");
    const auto source = resources.model("source");
    ASSERT_TRUE(model);
    ASSERT_TRUE(lens);
    ASSERT_TRUE(source);
    const auto entities = restored.entitiesWith<ModelComponent>();
    ASSERT_EQ(entities.size(), 1u);
    EXPECT_EQ(entities.front().get<ModelComponent>().model, *model);

    const auto& nodes = (*model)->nodes();
    ASSERT_EQ(nodes.size(), 4u);
    ASSERT_FALSE((*lens)->nodes().empty());
    ASSERT_GE((*source)->nodes().size(), 2u);
    EXPECT_EQ(nodes.back().parent, 0u);
    EXPECT_EQ(nodes.back().mesh, (*lens)->nodes()[0].mesh);
    EXPECT_EQ(nodes[1].mesh, (*source)->nodes()[1].mesh);

    for (const Str parent : {"absent", "part"}) {
        const auto badParent = loader.load(
            {{"bad", AttachmentResource{"source", parent, "lens", "extra"}}},
            restored.resources()
        );
        ASSERT_FALSE(badParent);
        EXPECT_EQ(badParent.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_FALSE(resources.model("bad"));
    }
    EXPECT_EQ(resources.model("attachment"), *model);
}

TEST_F(Assets, RestoresMissingModelBoxesAndPreservesExplicitCustomBoxes) {
    const auto path =
        kc::Path::join(kc::Path{directory.string()}, "bounds.scene");
    const kc::FileSystem files;
    const Str legacy = R"({
        "version": 1,
        "resources": {
            "cube": {
                "kind": "cube", "name": "Cube", "shader": "shader.bin",
                "baseColor": [1,1,1,1], "perceptualRoughness": 1,
                "metallic": 0, "emissiveRadiance": [0,0,0]
            }
        },
        "entities": [
            {"components": {"model": "cube"}},
            {"components": {
                "boundingBox": {"source": "custom", "center": [1,2,3], "halfExtents": [4,5,6]},
                "model": "cube"
            }},
            {"components": {
                "model": "cube",
                "boundingBox": {"source": "custom", "center": [1,2,3], "halfExtents": [4,5,6]}
            }},
            {"components": {}}
        ]
    })";
    ASSERT_TRUE(files.writeFile(path, legacy));

    SceneSerializer serializer{*assets};
    const auto loaded = serializer.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();

    const auto custom =
        BoundingBoxComponent{CustomBounds{{1, 2, 3}, {4, 5, 6}}};
    const auto expectRestored = [&](const Scene& scene) {
        const auto entities = scene.entitiesWith<>();
        ASSERT_EQ(entities.size(), 4);
        ASSERT_TRUE(entities[0].read<BoundingBoxComponent>());
        EXPECT_TRUE(
            std::holds_alternative<ModelBounds>(
                entities[0].get<BoundingBoxComponent>().source
            )
        );
        ASSERT_TRUE(entities[1].read<BoundingBoxComponent>());
        ASSERT_TRUE(entities[2].read<BoundingBoxComponent>());
        EXPECT_EQ(entities[1].get<BoundingBoxComponent>(), custom);
        EXPECT_EQ(entities[2].get<BoundingBoxComponent>(), custom);
        EXPECT_FALSE(entities[3].read<BoundingBoxComponent>());
        ASSERT_TRUE(entities[0].read<ModelComponent>());
        const auto& bounds = entities[0].get<ModelComponent>().model->bounds();
        EXPECT_EQ(bounds.min, Vec3f{-0.5f});
        EXPECT_EQ(bounds.max, Vec3f{0.5f});
    };
    expectRestored(**loaded);

    const auto original = files.readFile(path);
    ASSERT_TRUE(original);
    ASSERT_TRUE(SceneSerializer::save(**loaded, path));
    const auto written = files.readFile(path);
    ASSERT_TRUE(written);
    EXPECT_NE(*written, *original);
    const auto reloaded = serializer.load(path);
    ASSERT_TRUE(reloaded) << reloaded.error().message();
    expectRestored(**reloaded);
}

TEST_F(Assets, LoadsAndSerializesPrimitiveShapesWithSharedMaterialInputs) {
    Scene scene;
    const PrimitiveResource cube{
        .shape = PrimitiveShape::cube, .name = "cube", .shader = "shader.bin"
    };
    const PrimitiveResource sphere{
        .shape = PrimitiveShape::sphere,
        .name = "sphere",
        .shader = "shader.bin"
    };
    SceneResourceLoader loader{*assets};
    auto batch = loader.load(
        {{"cube", cube}, {"sphere", sphere}, {"sphere2", sphere}},
        scene.resources()
    );
    ASSERT_TRUE(batch) << batch.error().message();
    ASSERT_TRUE(scene.addResources(std::move(*batch)));
    const auto cubeModel = scene.resources().model("cube");
    const auto sphereModel = scene.resources().model("sphere");
    const auto sphere2Model = scene.resources().model("sphere2");
    ASSERT_TRUE(cubeModel && sphereModel && sphere2Model);
    for (const auto& model : {*cubeModel, *sphereModel, *sphere2Model}) {
        ASSERT_FALSE(model->nodes().empty());
        ASSERT_TRUE(model->nodes().front().mesh);
        ASSERT_FALSE(model->nodes().front().mesh->parts().empty());
    }
    const auto& cubePart = (*cubeModel)->nodes().front().mesh->parts().front();
    const auto& spherePart =
        (*sphereModel)->nodes().front().mesh->parts().front();
    const auto& sphere2Part =
        (*sphere2Model)->nodes().front().mesh->parts().front();
    const auto cubeHandle = cubePart.geometry.handle();
    const auto sphereHandle = spherePart.geometry.handle();
    const auto sphere2Handle = sphere2Part.geometry.handle();
    ASSERT_TRUE(cubeHandle && sphereHandle && sphere2Handle);
    EXPECT_NE(*cubeHandle, *sphereHandle);
    EXPECT_EQ(*sphereHandle, *sphere2Handle);
    EXPECT_EQ(
        cubePart.material->parameters().resources.textures,
        spherePart.material->parameters().resources.textures
    );
    EXPECT_EQ(device.textures.size(), 1u);
    const auto sphereGeometry = ProceduralGeometry::sphere();
    EXPECT_TRUE(std::ranges::any_of(device.buffers, [&](const auto& entry) {
        return entry.second.bytes == sphereGeometry.vertexData;
    }));
    const auto badAttachment = loader.load(
        {{"attachment", AttachmentResource{"cube", "cube", "sphere", "extra"}}},
        scene.resources()
    );
    ASSERT_FALSE(badAttachment);
    EXPECT_EQ(badAttachment.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(scene.resources().descriptions().contains("attachment"));

    auto invalid = sphere;
    invalid.shape = static_cast<PrimitiveShape>(-1);
    const auto invalidShape =
        loader.load({{"invalid", invalid}}, scene.resources());
    ASSERT_FALSE(invalidShape);
    EXPECT_EQ(invalidShape.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(scene.resources().descriptions().contains("invalid"));

    ASSERT_TRUE(scene.addModel(*sphereModel));
    const auto path =
        kc::Path::join(kc::Path{directory.string()}, "shapes.scene");
    SceneSerializer serializer{*assets};
    ASSERT_TRUE(SceneSerializer::save(scene, path));
    const auto bytes = kc::FileSystem{}.readFile(path);
    ASSERT_TRUE(bytes);
    const auto json = kc::Json::parse(*bytes);
    EXPECT_EQ(json["resources"]["cube"]["kind"], "cube");
    EXPECT_EQ(json["resources"]["sphere"]["kind"], "sphere");
    const auto restored = serializer.load(path);
    ASSERT_TRUE(restored) << restored.error().message();
    const auto& descriptions = (*restored)->resources().descriptions();
    const auto entry = descriptions.find("sphere");
    ASSERT_NE(entry, descriptions.end());
    const auto* primitive = std::get_if<PrimitiveResource>(&entry->second);
    ASSERT_NE(primitive, nullptr);
    EXPECT_EQ(*primitive, sphere);
}

TEST_F(Assets, RejectsInvalidGraphBeforeUploadingAndRollsBackFailedUploads) {
    Scene scene;
    SceneResourceLoader loader{*assets};
    const auto cycle = loader.load(
        {{"a", AttachmentResource{"b", "node", "cube", "extra"}},
         {"b", AttachmentResource{"a", "node", "cube", "extra"}},
         {"cube",
          PrimitiveResource{
              .shape = PrimitiveShape::cube,
              .name = "cube",
              .shader = "shader.bin"
          }}},
        scene.resources()
    );
    ASSERT_FALSE(cycle);
    EXPECT_EQ(cycle.error().code(), kc::ErrorCode::invalidArgument);

    const auto badPath = loader.load(
        {{"cube",
          PrimitiveResource{
              .shape = PrimitiveShape::cube,
              .name = "cube",
              .shader = "../shader.bin"
          }}},
        scene.resources()
    );
    ASSERT_FALSE(badPath);
    EXPECT_EQ(badPath.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(device.bufferAttempts, 0);

    device.failVertexBuffer = true;
    const auto failedUpload = loader.load(
        {{"cube",
          PrimitiveResource{
              .shape = PrimitiveShape::cube,
              .name = "cube",
              .shader = "shader.bin"
          }}},
        scene.resources()
    );
    ASSERT_FALSE(failedUpload);
    EXPECT_EQ(failedUpload.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(scene.resources().descriptions().empty());
    const auto absent = scene.resources().model("cube");
    ASSERT_FALSE(absent);
    EXPECT_EQ(absent.error().code(), kc::ErrorCode::invalidArgument);
    device.failVertexBuffer = false;
    auto retry = loader.load(
        {{"sphere",
          PrimitiveResource{
              .shape = PrimitiveShape::sphere,
              .name = "sphere",
              .shader = "shader.bin"
          }}},
        scene.resources()
    );
    ASSERT_TRUE(retry) << retry.error().message();
    ASSERT_TRUE(scene.addResources(std::move(*retry)));
}

TEST_F(Assets, PublishesPreparedBatchesWithoutReplacingExistingResources) {
    Scene scene;
    SceneResourceLoader loader{*assets};
    const auto cube = PrimitiveResource{
        .shape = PrimitiveShape::cube, .name = "cube", .shader = "shader.bin"
    };
    auto first = loader.load({{"cube", cube}}, scene.resources());
    auto second = loader.load({{"other", cube}}, scene.resources());
    auto conflicting =
        loader.load({{"cube", cube}, {"unpublished", cube}}, scene.resources());
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    ASSERT_TRUE(conflicting);
    EXPECT_TRUE(scene.resources().descriptions().empty());

    ASSERT_TRUE(scene.addResources(std::move(*first)));
    const auto published = scene.resources().model("cube");
    ASSERT_TRUE(published);
    ASSERT_TRUE(scene.addResources(std::move(*second)));

    const auto rejected = scene.addResources(std::move(*conflicting));
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(scene.resources().descriptions().size(), 2u);
    const auto unchanged = scene.resources().model("cube");
    ASSERT_TRUE(unchanged);
    EXPECT_EQ(*unchanged, *published);
    EXPECT_TRUE(scene.resources().model("other"));
    EXPECT_FALSE(scene.resources().model("unpublished"));
}

TEST_F(Assets, RetiresUnusedModelResourcesAndReusesTextureCapacity) {
    device.textureLimit = 1;
    Scene scene;
    SceneResourceLoader loader{*assets};
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    const PrimitiveResource sphere{
        .shape = PrimitiveShape::sphere,
        .name = "sphere",
        .shader = "shader.bin"
    };
    for (int replacement = 0; replacement < 4; ++replacement) {
        const auto key = std::to_string(replacement);
        {
            auto batch = loader.load({{key, sphere}}, scene.resources());
            ASSERT_TRUE(batch) << batch.error().message();
            const auto model = batch->model(key);
            ASSERT_TRUE(model);
            EXPECT_FALSE(scene.resources().model(key));
            ASSERT_TRUE(scene.addResources(std::move(*batch)));
            ASSERT_TRUE(entity->add<ModelComponent>(*model));
            // Even entities without a Transform own their attached model.
            const auto inUse = scene.removeUnusedModelResource(key);
            ASSERT_TRUE(inUse);
            EXPECT_FALSE(*inUse);
            ASSERT_TRUE(entity->remove<ModelComponent>());
            const auto retired = scene.removeUnusedModelResource(key);
            ASSERT_TRUE(retired);
            EXPECT_TRUE(*retired);
            EXPECT_FALSE(scene.resources().model(key));
            EXPECT_TRUE(scene.resources().descriptions().empty());
        }
        // The next load drains releases before requesting new resources.
    }
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.buffers.empty());
    const auto absent = scene.removeUnusedModelResource("absent");
    ASSERT_FALSE(absent);
    EXPECT_EQ(absent.error().code(), kc::ErrorCode::invalidArgument);
    const auto path =
        kc::Path::join(kc::Path{directory.string()}, "retired.scene");
    ASSERT_TRUE(SceneSerializer::save(scene, path));
    const auto bytes = kc::FileSystem{}.readFile(path);
    ASSERT_TRUE(bytes);
    EXPECT_TRUE(kc::Json::parse(*bytes)["resources"].empty());
}

TEST_F(Assets, PublishesAttachmentsOnlyWithTheirLoadedDependencies) {
    Scene scene;
    Scene other;
    SceneResourceLoader loader{*assets};
    const auto cube = PrimitiveResource{
        .shape = PrimitiveShape::cube, .name = "cube", .shader = "shader.bin"
    };
    auto originals =
        loader.load({{"base", cube}, {"mesh", cube}}, scene.resources());
    auto replacements =
        loader.load({{"base", cube}, {"mesh", cube}}, other.resources());
    ASSERT_TRUE(originals);
    ASSERT_TRUE(replacements);
    ASSERT_TRUE(scene.addResources(std::move(*originals)));
    ASSERT_TRUE(other.addResources(std::move(*replacements)));

    const auto descriptions = SceneResourceDescriptions{
        {"attachment", AttachmentResource{"base", "cube", "mesh", "extra"}}
    };
    auto wrongScene = loader.load(descriptions, scene.resources());
    ASSERT_TRUE(wrongScene) << wrongScene.error().message();
    const auto rejected = other.addResources(std::move(*wrongScene));
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(other.resources().descriptions().size(), 2u);
    EXPECT_FALSE(other.resources().model("attachment"));

    auto batch = loader.load(descriptions, scene.resources());
    ASSERT_TRUE(batch);
    ASSERT_TRUE(scene.addResources(std::move(*batch)));
    const auto attached = scene.resources().model("attachment");
    const auto base = scene.resources().model("base");
    const auto mesh = scene.resources().model("mesh");
    ASSERT_TRUE(attached && base && mesh);
    ASSERT_EQ((*attached)->nodes().size(), 2u);
    EXPECT_EQ((*attached)->nodes()[0].mesh, (*base)->nodes()[0].mesh);
    EXPECT_EQ((*attached)->nodes()[1].mesh, (*mesh)->nodes()[0].mesh);
    for (const Str key : {"base", "mesh"}) {
        const auto retained = scene.removeUnusedModelResource(key);
        ASSERT_TRUE(retained);
        EXPECT_FALSE(*retained);
    }
    const auto removed = scene.removeUnusedModelResource("attachment");
    ASSERT_TRUE(removed);
    EXPECT_TRUE(*removed);
    const auto removedMesh = scene.removeUnusedModelResource("mesh");
    ASSERT_TRUE(removedMesh);
    EXPECT_TRUE(*removedMesh);
}

TEST_F(Assets, RetainsInactivePanoramaAcrossSceneRoundTrip) {
    std::ofstream panorama(directory / "sky.hdr", std::ios::binary);
    panorama << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
    constexpr char pixels[8]{};
    panorama.write(pixels, sizeof(pixels));
    panorama.close();

    Scene scene;
    auto batch = SceneResourceLoader{*assets}.load(
        {{"sky", PanoramaResource{"sky.hdr", "shader.bin"}}}, scene.resources()
    );
    ASSERT_TRUE(batch) << batch.error().message();
    ASSERT_TRUE(scene.addResources(std::move(*batch)));
    const auto sky = scene.resources().skybox("sky");
    ASSERT_TRUE(sky);
    ASSERT_TRUE(scene.setSkybox(*sky));
    EXPECT_EQ(scene.resources().keyFor(*sky), Str{"sky"});

    ASSERT_TRUE(scene.clearSkybox());
    const kc::Path path{(directory / "panorama.scene").string()};
    const SceneSerializer serializer{*assets};
    ASSERT_TRUE(SceneSerializer::save(scene, path));
    const auto loaded = serializer.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();
    EXPECT_TRUE(
        std::holds_alternative<ClearBackground>((*loaded)->background())
    );

    const auto restoredSky = (*loaded)->resources().skybox("sky");
    ASSERT_TRUE(restoredSky);
    ASSERT_TRUE((*loaded)->setSkybox(*restoredSky));
    ASSERT_TRUE(SceneSerializer::save(**loaded, path));
    const auto reopened = serializer.load(path);
    ASSERT_TRUE(reopened) << reopened.error().message();
    EXPECT_TRUE(std::holds_alternative<Skybox>((*reopened)->background()));
}

TEST_F(GlbModels, LoadsHierarchyAndSharesPublishedMeshes) {
    const auto material = makeMaterial();
    ASSERT_TRUE(material) << material.error().message();
    writeGlb(document());
    const auto model = assets->loadModel("model.glb", *material);
    ASSERT_TRUE(model) << model.error().message();

    const auto& nodes = (*model)->nodes();
    ASSERT_EQ(nodes.size(), 3);
    EXPECT_EQ(nodes[0].name, "group");
    EXPECT_FALSE(nodes[0].mesh);
    EXPECT_EQ(nodes[1].parent, 0);
    EXPECT_FALSE(nodes[2].parent);
    EXPECT_EQ(nodes[1].name, nodes[2].name);
    ASSERT_TRUE(nodes[1].mesh);
    EXPECT_EQ(nodes[1].mesh, nodes[2].mesh);
    ASSERT_EQ(nodes[1].mesh->parts().size(), 2);
    for (const auto& part : nodes[1].mesh->parts()) {
        EXPECT_EQ(part.material, *material);
        EXPECT_TRUE(part.geometry.handle());
    }
    EXPECT_EQ(device.bufferAttempts, 4);
    ASSERT_EQ(device.buffers.size(), 4);

    auto expected = GeometryDataBuilder<Vertex3>{}
                        .addVertex(Vec3f{0, 0, 0}, Vec3f{0, 0, 1}, Vec2f{0, 0})
                        .addVertex(Vec3f{1, 0, 0}, Vec3f{0, 0, 1}, Vec2f{1, 0})
                        .addVertex(Vec3f{0, 1, 0}, Vec3f{0, 0, 1}, Vec2f{0, 1})
                        .addIndices({2, 1, 0})
                        .build();
    const auto hasBuffer = [&](const Bytes& bytes, DeviceBufferUsage usage) {
        return std::ranges::any_of(device.buffers, [&](const auto& entry) {
            return entry.second.usage == usage && entry.second.bytes == bytes;
        });
    };
    EXPECT_TRUE(
        hasBuffer(expected.vertexData, DeviceBufferUsage::vertexBuffer)
    );
    EXPECT_TRUE(hasBuffer(expected.indexData, DeviceBufferUsage::indexBuffer));
    EXPECT_TRUE(hasBuffer(
        triangleGeometry().vertexData, DeviceBufferUsage::vertexBuffer
    ));
    EXPECT_TRUE(
        hasBuffer(triangleGeometry().indexData, DeviceBufferUsage::indexBuffer)
    );

    const auto request =
        RenderRequestBuilder{}.addModel({.model = *model}).build();
    ASSERT_TRUE(request) << request.error().message();
    ASSERT_EQ(request->scene.drawGroups.size(), 4);
    ASSERT_EQ(request->scene.drawGroups.front().parameters.size(), 1);
    const auto& block = request->scene.drawGroups.front().parameters.front();
    ASSERT_EQ(block.bytes.size(), sizeof(TransformParameters));
    TransformParameters transform;
    std::memcpy(&transform, block.bytes.data(), sizeof(transform));
    const auto origin = transform.modelToWorld * Vec4f{0, 0, 0, 1};
    EXPECT_NEAR(origin.x, 1.0f, 1e-5f);
    EXPECT_NEAR(origin.y, 0.0f, 1e-5f);
    EXPECT_EQ(nodes[2].localToParent[3], (Vec4f{0, 0, 4, 1}));
}

TEST_F(GlbModels, ImportsAuthoredFactorsAndSharesMaterialsBySourceSlot) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();

    auto doc = document();
    doc["materials"] = kc::Json::parse(R"([
        {"pbrMetallicRoughness": {"baseColorFactor": [0.25, 0.5, 1, 0.75],
                                  "metallicFactor": 0.25, "roughnessFactor": 0.5}},
        {"pbrMetallicRoughness": {"baseColorFactor": [1, 0.25, 0, 1],
                                  "metallicFactor": 0.75, "roughnessFactor": 0.25}},
        {"alphaMode": "BLEND"}
    ])");
    auto& primitives = doc["meshes"][0]["primitives"];
    const auto unassigned = primitives[1];
    primitives[0]["material"] = 1;
    primitives[1]["material"] = 0;
    const auto reused = primitives[0];
    primitives.push_back(reused);
    primitives.push_back(unassigned);
    doc["meshes"][1]["primitives"][0]["material"] = 2;
    writeGlb(doc);

    auto model = assets->loadModel("model.glb", *shader);
    ASSERT_TRUE(model) << model.error().message();
    {
        const auto& nodes = (*model)->nodes();
        ASSERT_EQ(nodes.size(), 3);
        ASSERT_TRUE(nodes[1].mesh);
        EXPECT_EQ(nodes[1].mesh, nodes[2].mesh);
        const auto& parts = nodes[1].mesh->parts();
        ASSERT_EQ(parts.size(), 4);
        EXPECT_NE(parts[0].material, parts[1].material);
        EXPECT_EQ(parts[0].material, parts[2].material);
        EXPECT_NE(parts[0].material, parts[3].material);
        EXPECT_NE(parts[1].material, parts[3].material);

        ASSERT_EQ(device.textures.size(), 1);
        ASSERT_EQ(device.samplers.size(), 1);
        const auto& [textureHandle, white] = *device.textures.begin();
        EXPECT_EQ(white.width, 1);
        EXPECT_EQ(white.height, 1);
        EXPECT_EQ(white.format, TextureFormat::rgba8unormSrgb);
        EXPECT_EQ(white.pixels, (Bytes{255, 255, 255, 255}));
        const auto samplerHandle = device.samplers.begin()->first;

        struct Factors {
            Vec4f color;
            MetallicRoughnessParameters surface;
        };
        const Factors warm{{1, 0.25f, 0, 1}, {0.25f, 0.75f}};
        const Factors cool{{0.25f, 0.5f, 1, 0.75f}, {0.5f, 0.25f}};
        const std::array expected{
            warm, cool, warm, Factors{Vec4f{1.0f}, {1, 1}}
        };
        const auto request =
            RenderRequestBuilder{}.addModel({.model = *model}).build();
        ASSERT_TRUE(request) << request.error().message();
        ASSERT_EQ(request->scene.drawGroups.size(), 8);
        EXPECT_EQ(request->resources.textures, std::vector{textureHandle});
        EXPECT_EQ(request->resources.samplers, std::vector{samplerHandle});

        for (u64 i = 0; i < request->scene.drawGroups.size(); ++i) {
            const auto& factors = expected[i % expected.size()];
            const auto& item = request->scene.drawGroups[i];
            EXPECT_TRUE(item.castsShadows);
            EXPECT_EQ(
                item.sampledResources.textures, request->resources.textures
            );
            EXPECT_EQ(
                item.sampledResources.samplers, request->resources.samplers
            );
            const auto expectBlock = [&](const ShaderParameterBlock& block) {
                const auto found = std::ranges::find(
                    item.parameters, block.name, &ShaderParameterBlock::name
                );
                ASSERT_NE(found, item.parameters.end());
                EXPECT_EQ(found->bytes, block.bytes);
            };
            expectBlock(
                ShaderParameterBlock::fromValue("baseColor", factors.color)
            );
            expectBlock(
                ShaderParameterBlock::fromValue("surface", factors.surface)
            );
        }
    }

    model->reset();
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.samplers.empty());
    EXPECT_TRUE(device.buffers.empty());
}

TEST_F(GlbModels, RejectsUnsupportedAuthoredMaterialsBeforeUploading) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    const auto pending = assets->loadModel("model.glb", *shader);
    ASSERT_FALSE(pending);
    EXPECT_EQ(pending.error().code(), ErrorCode::assetNotReady);
    publish();

    const std::array unsupported{
        R"({"alphaMode":"BLEND"})",
        R"({"alphaMode":"MASK"})",
        R"({"doubleSided":true})",
        R"({"emissiveFactor":[1.1,0,0]})",
        R"({"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}})",
        R"({"pbrMetallicRoughness":{"metallicRoughnessTexture":{"index":0}}})",
        R"({"normalTexture":{"index":0}})",
        R"({"occlusionTexture":{"index":0}})",
        R"({"emissiveTexture":{"index":0}})",
        R"({"pbrMetallicRoughness":{"baseColorFactor":[1,1,1,2]}})",
        R"({"pbrMetallicRoughness":{"roughnessFactor":-0.1}})",
        R"({"pbrMetallicRoughness":{"metallicFactor":1.1}})",
    };
    for (const auto* material : unsupported) {
        SCOPED_TRACE(material);
        auto doc = document();
        doc["materials"] = {kc::Json::parse(material)};
        doc["textures"] = kc::Json::parse(R"([{"source":0}])");
        doc["images"] = kc::Json::parse(R"([{"uri":"external.png"}])");
        doc["meshes"][0]["primitives"][0]["material"] = 0;
        writeGlb(doc);
        const auto model = assets->loadModel("model.glb", *shader);
        ASSERT_FALSE(model);
        EXPECT_EQ(model.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_NE(model.error().message().find("material 0"), Str::npos);
    }

    auto vertexColored = document();
    vertexColored["meshes"][0]["primitives"][0]["attributes"]["COLOR_0"] = 0;
    writeGlb(vertexColored);
    EXPECT_FALSE(assets->loadModel("model.glb", *shader));
    EXPECT_EQ(device.bufferAttempts, 0);
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.samplers.empty());

    const auto overrideMaterial = makeMaterial();
    ASSERT_TRUE(overrideMaterial);
    EXPECT_TRUE(assets->loadModel("model.glb", *overrideMaterial));
}

TEST_F(
    GlbModels, ImportsSurfaceMapsWithRoleSpecificFormatsAndGeneratedTangents
) {
    auto doc = texturedDocument();
    auto& material = doc["materials"][0];
    material["normalTexture"] = {{"index", 1}, {"scale", 0.35}};
    material["pbrMetallicRoughness"]["metallicRoughnessTexture"] = {
        {"index", 0}
    };
    material["emissiveTexture"] = {{"index", 0}};
    material["emissiveFactor"] = {0.5, 0.25, 1.0};
    // Match the fixture's +Z normals with counterclockwise winding.
    doc["meshes"][0]["primitives"][0].erase("indices");
    writeTexturedGlb(doc);
    const kc::Path path{(directory / "model.glb").string()};
    const auto model = GltfLoader::load(path, GltfMaterialMode::authored);
    ASSERT_TRUE(model) << model.error().message();
    const auto& maps = model->materials.entries.front();
    ASSERT_TRUE(
        maps.normalMap && maps.metallicRoughnessMap && maps.emissiveMap
    );
    EXPECT_FLOAT_EQ(maps.normalScale, 0.35f);
    EXPECT_EQ(maps.emissive, Vec3f(0.5f, 0.25f, 1.0f));
    EXPECT_EQ(maps.baseColorMap.texture, maps.emissiveMap->texture);
    EXPECT_EQ(maps.normalMap->texture, maps.metallicRoughnessMap->texture);
    EXPECT_NE(maps.normalMap->sampler, maps.metallicRoughnessMap->sampler);
    const auto& images = model->materials.textures;
    EXPECT_EQ(
        images.at(maps.normalMap->texture).format, TextureFormat::rgba8unorm
    );
    EXPECT_EQ(
        images.at(maps.emissiveMap->texture).format,
        TextureFormat::rgba8unormSrgb
    );
    const auto& geometry = model->meshes.front().primitives.front().geometry;
    Vertex3 vertex;
    ASSERT_GE(geometry.vertexData.size(), sizeof(vertex));
    std::memcpy(&vertex, geometry.vertexData.data(), sizeof(vertex));
    EXPECT_EQ(vertex.tangent, Vec4f(1, 0, 0, 1));
}

TEST_F(GlbModels, PreservesAuthoredTangentDirectionAndHandedness) {
    writeGlbWithTangents("VEC4");

    const kc::Path path{(directory / "model.glb").string()};
    const auto authored = GltfLoader::load(path, GltfMaterialMode::authored);
    ASSERT_TRUE(authored) << authored.error().message();
    const auto& data =
        authored->meshes.front().primitives.front().geometry.vertexData;
    Vertex3 vertex;
    ASSERT_GE(data.size(), sizeof(vertex));
    std::memcpy(&vertex, data.data(), sizeof(vertex));
    EXPECT_EQ(vertex.tangent, Vec4f(0, 1, 0, -1));
}

TEST_F(GlbModels, RejectsTangentsWithoutHandedness) {
    writeGlbWithTangents("VEC3");

    const kc::Path path{(directory / "model.glb").string()};
    const auto invalid = GltfLoader::load(path, GltfMaterialMode::authored);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
}

TEST_F(GlbModels, RequiresUvsOnEveryPrimitiveSharingANormalMap) {
    auto doc = texturedDocument();
    doc["materials"][0]["normalTexture"] = {{"index", 1}};
    auto& second = doc["meshes"][0]["primitives"][1];
    second["material"] = 0;
    second["attributes"].erase("TEXCOORD_0");
    writeTexturedGlb(doc);

    const kc::Path path{(directory / "model.glb").string()};
    const auto invalid = GltfLoader::load(path, GltfMaterialMode::authored);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_NE(invalid.error().message().find("TEXCOORD_0"), Str::npos);
    EXPECT_TRUE(GltfLoader::load(path, GltfMaterialMode::override));
}

TEST_F(GlbModels, SharesEmbeddedImagesAndEffectiveSamplers) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    writeTexturedGlb(texturedDocument());

    const auto model = assets->loadModel("model.glb", *shader);
    ASSERT_TRUE(model) << model.error().message();
    const auto& mesh = (*model)->nodes()[1].mesh;
    ASSERT_TRUE(mesh);
    ASSERT_EQ(mesh->parts().size(), 4);
    ASSERT_EQ(device.textures.size(), 3);
    ASSERT_EQ(device.samplers.size(), 2);

    const auto& first = mesh->parts()[0].material->parameters().resources;
    const auto& second = mesh->parts()[1].material->parameters().resources;
    const auto& third = mesh->parts()[2].material->parameters().resources;
    const auto& fourth = mesh->parts()[3].material->parameters().resources;
    EXPECT_EQ(first.textures, second.textures);
    EXPECT_NE(first.samplers, second.samplers);
    EXPECT_EQ(first.samplers, third.samplers);
    EXPECT_EQ(first.samplers, fourth.samplers);

    const auto& linear = device.samplers.at(first.samplers.at(0));
    const auto& nearest = device.samplers.at(second.samplers.at(0));
    EXPECT_EQ(linear.filter, TextureFilter::linear);
    EXPECT_EQ(linear.addressMode, TextureAddressMode::repeat);
    EXPECT_EQ(nearest.filter, TextureFilter::nearest);
    EXPECT_EQ(nearest.addressMode, TextureAddressMode::clampToEdge);

    const auto& png = device.textures.at(first.textures.at(0));
    const auto& jpeg = device.textures.at(third.textures.at(0));
    const auto& white = device.textures.at(fourth.textures.at(0));
    EXPECT_EQ(png.width, 4);
    EXPECT_EQ(png.height, 2);
    EXPECT_EQ(png.format, TextureFormat::rgba8unormSrgb);
    EXPECT_TRUE(std::ranges::equal(png.pixels, test::baseColorPngPixels));
    EXPECT_EQ(jpeg.width, 2);
    EXPECT_EQ(jpeg.height, 1);
    EXPECT_EQ(jpeg.format, TextureFormat::rgba8unormSrgb);
    ASSERT_EQ(jpeg.pixels.size(), 8);
    for (u32 channel = 0; channel < 3; ++channel) {
        EXPECT_NEAR(jpeg.pixels[channel], 48, 2);
        EXPECT_NEAR(jpeg.pixels[channel + 4], 192, 2);
    }
    EXPECT_EQ(jpeg.pixels[3], 255);
    EXPECT_EQ(jpeg.pixels[7], 255);
    EXPECT_EQ(white.pixels, (Bytes{255, 255, 255, 255}));
}

TEST_F(GlbModels, RejectsInvalidEmbeddedBaseColorBeforeUploading) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    const auto check = [&](const kc::Json& doc, std::string_view message) {
        writeTexturedGlb(doc);
        const auto model = assets->loadModel("model.glb", *shader);
        ASSERT_FALSE(model);
        EXPECT_NE(model.error().message().find(message), Str::npos)
            << model.error().message();
    };

    auto doc = texturedDocument();
    doc["images"][0]["mimeType"] = "image/jpeg";
    check(doc, "Invalid or incomplete PNG/JPEG");

    doc = texturedDocument();
    doc["bufferViews"][3]["byteLength"] = test::baseColorPng.size() - 8;
    check(doc, "Invalid or incomplete PNG/JPEG");

    doc = texturedDocument();
    doc["bufferViews"][4]["byteLength"] = test::baseColorJpeg.size() - 2;
    check(doc, "Invalid or incomplete PNG/JPEG");

    doc = texturedDocument();
    auto& second = doc["meshes"][0]["primitives"][1];
    second["material"] = 0;
    second["attributes"].erase("TEXCOORD_0");
    check(doc, "requires TEXCOORD_0");

    doc = texturedDocument();
    doc["samplers"][0]["magFilter"] = 9729;
    check(doc, "Unsupported glTF material sampler");

    doc = texturedDocument();
    doc["samplers"][0]["wrapT"] = 10497;
    check(doc, "Unsupported glTF material sampler");

    doc = texturedDocument();
    doc["samplers"][0]["wrapS"] = 33648;
    doc["samplers"][0]["wrapT"] = 33648;
    check(doc, "Unsupported glTF material sampler");

    EXPECT_EQ(device.bufferAttempts, 0);
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.samplers.empty());
}

TEST(EmbeddedImages, ChecksDecodedSizeBeforeAllocatingPixels) {
    const auto image = ImageLoader::decode(
        test::baseColorPng, ImageFormat::png,
        test::baseColorPngPixels.size() - 1
    );
    ASSERT_FALSE(image);
    EXPECT_EQ(
        image.error().message(), "Model exceeds the decoded image byte limit"
    );
}

class GltfSidecars : public GlbModels {
   protected:
    static constexpr auto modelPath = "props/sample/model.gltf";
    static constexpr auto geometryPath = "props/sample/geometry/mesh%20.bin";
    static constexpr auto pngPath = "props/sample/images/base % ♻.png";
    static constexpr auto jpegPath = "props/sample/images/detail.jpg";

    static kc::Json separateDocument() {
        auto doc = texturedDocument();
        auto& views = doc["bufferViews"];
        views.erase(views.begin() + 3, views.end());
        doc["buffers"] = kc::Json::parse(R"([
            {"uri":"geometry/mesh%2520.bin","byteLength":87}
        ])");
        doc["images"] = kc::Json::parse(R"([
            {"uri":"images/base%20%25%20%E2%99%BB.png"},
            {"uri":"images/detail.jpg","mimeType":"image/jpeg"}
        ])");
        return doc;
    }

    void writeDocument(const kc::Json& doc) {
        std::filesystem::create_directories(
            (directory / modelPath).parent_path()
        );
        std::ofstream file(directory / modelPath);
        file << "\n    " << doc.dump();
        ASSERT_TRUE(file);
    }

    void writeSidecar(const char* path, CBytesView bytes) {
        const auto target = directory / path;
        std::filesystem::create_directories(target.parent_path());
        std::ofstream file(target, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        ASSERT_TRUE(file);
    }

    void writeSidecars() {
        writeSidecar(geometryPath, geometryBytes());
        writeSidecar(pngPath, test::baseColorPng);
        writeSidecar(jpegPath, test::baseColorJpeg);
    }
};

TEST_F(GltfSidecars, CollectsEverySourceOnceAndRejectsTraversal) {
    const auto path = kc::Path::join(directory.string(), modelPath);
    auto doc = separateDocument();
    doc["images"].push_back(doc["images"][0]);
    writeDocument(doc);
    EXPECT_FALSE(GltfFiles::collect(path));
    writeSidecars();
    const auto files = GltfFiles::collect(path);
    ASSERT_TRUE(files) << files.error().message();
    EXPECT_EQ(files->size(), 4u);
    EXPECT_TRUE(files->contains("geometry/mesh%20.bin"));
    EXPECT_TRUE(files->contains("images/base % ♻.png"));
    doc["images"][2]["uri"] = "%2e%2e/escape";
    writeDocument(doc);
    EXPECT_FALSE(GltfFiles::collect(path));
}

TEST_F(GltfSidecars, MatchesGlbWhenLoadedFromNestedDirectory) {
    auto binaryDoc = texturedDocument();
    auto sidecarDoc = separateDocument();
    for (auto* doc : {&binaryDoc, &sidecarDoc}) {
        (*doc)["materials"][0]["emissiveTexture"] = {{"index", 2}};
        (*doc)["materials"][0]["emissiveFactor"] = {0.5, 0.25, 1.0};
    }
    writeTexturedGlb(binaryDoc);
    writeDocument(sidecarDoc);
    writeSidecars();

    const auto binary = GltfLoader::load(
        kc::Path{(directory / "model.glb").string()}, GltfMaterialMode::authored
    );
    const auto separate = GltfLoader::load(
        kc::Path{(directory / modelPath).string()}, GltfMaterialMode::authored
    );
    ASSERT_TRUE(binary) << binary.error().message();
    ASSERT_TRUE(separate) << separate.error().message();
    ASSERT_EQ(separate->nodes.size(), binary->nodes.size());
    for (u64 i = 0; i < separate->nodes.size(); ++i) {
        const auto& expected = binary->nodes[i];
        const auto& actual = separate->nodes[i];
        EXPECT_EQ(actual.meshIndex, expected.meshIndex);
        EXPECT_EQ(actual.node.name, expected.node.name);
        EXPECT_EQ(actual.node.parent, expected.node.parent);
        EXPECT_EQ(actual.node.localToParent, expected.node.localToParent);
    }

    const auto& expectedParts = binary->meshes.front().primitives;
    const auto& actualParts = separate->meshes.front().primitives;
    ASSERT_EQ(actualParts.size(), expectedParts.size());
    for (u64 i = 0; i < actualParts.size(); ++i) {
        EXPECT_EQ(actualParts[i].materialSlot, expectedParts[i].materialSlot);
        EXPECT_EQ(
            actualParts[i].geometry.vertexData,
            expectedParts[i].geometry.vertexData
        );
        EXPECT_EQ(
            actualParts[i].geometry.indexData,
            expectedParts[i].geometry.indexData
        );
    }

    const auto& expectedImages = binary->materials.textures;
    const auto& actualImages = separate->materials.textures;
    ASSERT_EQ(actualImages.size(), expectedImages.size());
    for (u64 i = 0; i < actualImages.size(); ++i) {
        EXPECT_EQ(actualImages[i].width, expectedImages[i].width);
        EXPECT_EQ(actualImages[i].height, expectedImages[i].height);
        EXPECT_EQ(actualImages[i].format, expectedImages[i].format);
        EXPECT_EQ(actualImages[i].pixels, expectedImages[i].pixels);
    }

    writeMappedShader();
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    auto model = assets->loadModel(modelPath, *shader);
    ASSERT_TRUE(model) << model.error().message();
    EXPECT_EQ((*model)->nodes()[1].mesh, (*model)->nodes()[2].mesh);
    const auto& parameters =
        (*model)->nodes()[1].mesh->parts().front().material->parameters();
    ASSERT_EQ(parameters.resources.textures.size(), 2);
    const auto block = std::ranges::find(
        parameters.blocks, "surfaceMaps", &ShaderParameterBlock::name
    );
    ASSERT_NE(block, parameters.blocks.end());
    SurfaceMapParameters maps;
    ASSERT_EQ(block->bytes.size(), sizeof(maps));
    std::memcpy(&maps, block->bytes.data(), sizeof(maps));
    EXPECT_EQ(maps.hasEmissive, 1u);
    EXPECT_EQ(maps.hasNormal, 0u);
    EXPECT_EQ(device.buffers.size(), 8);
    EXPECT_EQ(device.textures.size(), 3);
    EXPECT_EQ(device.samplers.size(), 2);

    RenderRequestBuilder builder;
    builder.addModel({.model = *model});
    model->reset();
    ASSERT_TRUE(assets->waitForPending());
    const auto request = builder.build();
    ASSERT_TRUE(request) << request.error().message();
    ASSERT_FALSE(request->scene.drawGroups.empty());
    const auto& sampled = request->scene.drawGroups.front().sampledResources;
    EXPECT_EQ(sampled.textures, parameters.resources.textures);
    ASSERT_EQ(sampled.samplers.size(), 1);
    EXPECT_EQ(sampled.samplers.front(), parameters.resources.samplers.front());
    for (const auto handle : sampled.textures) {
        EXPECT_TRUE(device.textures.contains(handle));
        EXPECT_TRUE(std::ranges::contains(request->resources.textures, handle));
    }
}

TEST_F(GltfSidecars, RejectsInvalidUrisBeforeUploading) {
    const auto material = makeMaterial();
    ASSERT_TRUE(material);
    const std::array invalid{
        "https://host/mesh.bin",
        "file:mesh.bin",
        "//host/mesh.bin",
        "mesh.bin?",
        "mesh.bin#part",
        "/mesh.bin",
        "%2fmesh.bin",
        "../mesh.bin",
        "geometry/%2e%2e/mesh.bin",
        "..%2fmesh.bin",
        "C%3a/mesh.bin",
        "geometry%5cmesh.bin",
        "mesh%00.bin",
        "mesh%3F.bin",
        "mesh%23.bin",
        "mesh%2.bin",
        "mesh%.bin",
    };
    for (const auto* uri : invalid) {
        SCOPED_TRACE(uri);
        auto doc = separateDocument();
        doc["buffers"][0]["uri"] = uri;
        writeDocument(doc);
        const auto model = assets->loadModel(modelPath, *material);
        ASSERT_FALSE(model);
        EXPECT_EQ(model.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_NE(model.error().message().find("glTF buffer URI"), Str::npos);
    }
    EXPECT_EQ(device.bufferAttempts, 0);
}

TEST_F(GltfSidecars, ReportsMissingTruncatedAndSymlinkedFiles) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    writeDocument(separateDocument());
    const auto check = [&](std::error_code code, std::string_view message) {
        const auto model = assets->loadModel(modelPath, *shader);
        ASSERT_FALSE(model);
        EXPECT_EQ(model.error().code(), code);
        EXPECT_NE(model.error().message().find(message), Str::npos)
            << model.error().message();
    };

    check(kc::ErrorCode::fileNotFound, "glTF buffer URI");
    writeSidecars();
    std::filesystem::resize_file(directory / geometryPath, 86);
    check(kc::ErrorCode::invalidArgument, "Truncated glTF file");

    writeSidecar(geometryPath, geometryBytes());
    ASSERT_TRUE(std::filesystem::remove(directory / pngPath));
    check(kc::ErrorCode::fileNotFound, "glTF image URI");

    const auto material = makeMaterial();
    ASSERT_TRUE(material);
    EXPECT_TRUE(assets->loadModel(modelPath, *material));
    ASSERT_TRUE(assets->waitForPending());
    const auto bufferAttempts = device.bufferAttempts;

    std::filesystem::create_symlink(directory / jpegPath, directory / pngPath);
    check(kc::ErrorCode::invalidArgument, "Expected a regular file");
    ASSERT_TRUE(std::filesystem::remove(directory / pngPath));
    writeSidecar(pngPath, CBytesView{test::baseColorPng}.first(20));
    check(kc::ErrorCode::invalidArgument, "Invalid or incomplete PNG/JPEG");

    EXPECT_EQ(device.bufferAttempts, bufferAttempts);
    EXPECT_TRUE(device.textures.empty());
}

TEST_F(GltfSidecars, EnforcesCombinedSourceByteBudgetBeforeUploading) {
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    writeDocument(separateDocument());
    writeSidecars();
    std::filesystem::resize_file(directory / pngPath, 64 * 1024 * 1024);

    const auto model = assets->loadModel(modelPath, *shader);
    ASSERT_FALSE(model);
    EXPECT_EQ(model.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_NE(
        model.error().message().find("64 MiB source byte limit"), Str::npos
    );
    EXPECT_EQ(device.bufferAttempts, 0);
}

TEST_F(GlbModels, LoadsGuidWithBundledShaderAndRetriesFailedUpload) {
    const kc::FileSystem files;
    const auto root = kc::Path::join(directory.string(), "content");
    ASSERT_TRUE(files.createDirectory(root));
    writeTexturedGlb(texturedDocument());
    const auto id = AssetGuid::parse("a842fbce753c4db9b098675ef341bc32");
    ASSERT_TRUE(id);

    const auto path = kc::Path::join(root, "model.glb");
    ASSERT_TRUE(
        files.rename(kc::Path::join(directory.string(), "model.glb"), path)
    );
    const AssetLookup lookup = [&](const AssetGuid& guid,
                                   AssetKind expected) -> Result<kc::Path> {
        EXPECT_EQ(guid, *id);
        EXPECT_EQ(expected, AssetKind::model);
        return path;
    };
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    EXPECT_FALSE(assets->loadModel({}, *id, *shader));
    device.failTextureCreation = true;
    const auto failure = assets->loadModel(lookup, *id, *shader);
    ASSERT_FALSE(failure);
    EXPECT_EQ(failure.error().code(), ErrorCode::deviceOperationFailed);
    EXPECT_TRUE(failure.error().message().contains(id->text()));
    device.failTextureCreation = false;
    const auto model = assets->loadModel(lookup, *id, *shader);
    ASSERT_TRUE(model) << model.error().message();
    EXPECT_EQ((*model)->nodes()[1].mesh, (*model)->nodes()[2].mesh);
    EXPECT_EQ(device.textures.size(), 3u);
}

TEST_F(GlbModels, RetiresResourcesWhenAuthoredMaterialUploadsFail) {
    writeMappedShader();
    const auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    auto doc = texturedDocument();
    doc["materials"][0]["emissiveTexture"] = {{"index", 2}};
    doc["materials"][0]["emissiveFactor"] = {0.5, 0.25, 1.0};
    writeTexturedGlb(doc);

    for (const bool failTexture : {true, false}) {
        device.failTextureCreation = failTexture;
        device.failSamplerCreation = not failTexture;
        const auto failed = assets->loadModel("model.glb", *shader);
        ASSERT_FALSE(failed);
        EXPECT_EQ(failed.error().code(), ErrorCode::deviceOperationFailed);
        EXPECT_EQ(
            failed.error().message(), failTexture
                                          ? "Injected texture creation failure"
                                          : "Injected sampler creation failure"
        );
        ASSERT_TRUE(assets->waitForPending());
        EXPECT_TRUE(device.buffers.empty());
        EXPECT_TRUE(device.textures.empty());
        EXPECT_TRUE(device.samplers.empty());
    }

    device.failSamplerCreation = false;
    EXPECT_TRUE(assets->loadModel("model.glb", *shader));
}

TEST_F(GlbModels, RejectsInvalidDocumentsBeforeAnyUpload) {
    const auto material = makeMaterial();
    ASSERT_TRUE(material) << material.error().message();
    struct MalformedGlb {
        const char* name;
        void (*edit)(kc::Json&);
    };
    const MalformedGlb invalid[] = {
        {"ambiguous scene", [](auto& doc) { doc.erase("scene"); }},
        {"missing normal",
         [](auto& doc) {
             doc["meshes"][0]["primitives"][0]["attributes"].erase("NORMAL");
         }},
        {"accessor exceeds view",
         [](auto& doc) { doc["accessors"][0]["count"] = 20; }},
        {"overlapping vertices",
         [](auto& doc) { doc["bufferViews"][0]["byteStride"] = 4; }},
        {"misaligned UV",
         [](auto& doc) { doc["accessors"][2]["byteOffset"] = 1; }},
        {"missing embedded bytes",
         [](auto& doc) { doc["buffers"][0]["uri"] = "mesh.bin"; }},
        {"unsupported topology",
         [](auto& doc) { doc["meshes"][0]["primitives"][0]["mode"] = 1; }},
        {"required extension",
         [](auto& doc) {
             doc["extensionsUsed"] =
                 doc["extensionsRequired"] = {"EXT_meshopt_compression"};
         }},
        {"singular transform",
         [](auto& doc) { doc["nodes"][2]["scale"][1] = 0; }},
        {"cycle", [](auto& doc) { doc["nodes"][0]["children"] = {2}; }},
        {"invalid child",
         [](auto& doc) { doc["nodes"][2]["children"] = {10}; }},
    };
    for (const auto& bad : invalid) {
        SCOPED_TRACE(bad.name);
        auto doc = document();
        bad.edit(doc);
        writeGlb(doc);
        const auto model = assets->loadModel("model.glb", *material);
        ASSERT_FALSE(model);
        EXPECT_EQ(model.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_NE(model.error().message().find("model.glb"), Str::npos);
    }
    writeGlb(document(), 255);
    EXPECT_FALSE(assets->loadModel("model.glb", *material));
    writeGlb(document(), 0, true);
    EXPECT_FALSE(assets->loadModel("model.glb", *material));

    auto repeated = document();
    auto& primitives = repeated["meshes"][0]["primitives"];
    primitives = std::vector<kc::Json>(8193, primitives.front());
    writeGlb(repeated);
    const auto tooManyDraws = assets->loadModel("model.glb", *material);
    ASSERT_FALSE(tooManyDraws);
    EXPECT_NE(
        tooManyDraws.error().message().find("instantiated primitive limit"),
        Str::npos
    );
    EXPECT_EQ(device.bufferAttempts, 0);
}

TEST_F(GlbModels, RetiresPartialUploadsAndAllowsRetry) {
    auto material = makeMaterial();
    ASSERT_TRUE(material) << material.error().message();
    writeGlb(document());
    device.failBufferAttempt = 4;

    const auto failed = assets->loadModel("model.glb", *material);
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(failed.error().message(), "Injected buffer allocation failure");
    EXPECT_EQ(device.bufferAttempts, 4);
    EXPECT_EQ(device.buffers.size(), 2);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.buffers.empty());

    auto retry = assets->loadModel(
        kc::Path{(directory / "model.glb").string()}, *material
    );
    ASSERT_TRUE(retry) << retry.error().message();
    EXPECT_EQ(device.buffers.size(), 4);
    retry->reset();
    material->reset();
    ASSERT_TRUE(assets->shutdown());
    EXPECT_TRUE(device.buffers.empty());
}

TEST_F(GlbModels, RejectsMaterialInvalidatedByThePublicationWait) {
    const auto material = makeMaterial();
    ASSERT_TRUE(material) << material.error().message();
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    writeShader('B');
    ASSERT_TRUE(shader->reload());
    writeGlb(document());

    const auto model = assets->loadModel("model.glb", *material);
    ASSERT_FALSE(model);
    EXPECT_EQ(model.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        model.error().message(), "Rebuild material after asset replacement"
    );
    EXPECT_EQ(device.bufferAttempts, 4);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.buffers.empty());
}

TEST_F(Assets, ModelDrawsComposeHierarchyRetainAssetsAndKeepInstanceSnapshots) {
    std::ofstream(directory / "shader.bin.json") << R"({
        "entryPoints": [{"stage": "vertex", "name": "vertexMain", "parameters": []}],
        "globalScope": {"parameters": [{"name": "transform", "binding": {"index": 0},
            "type": {"kind": "constantBuffer", "elementVarLayout": {"type": {
                "sizes": [{"kind": "uniform", "value": 128}], "fields": []
            }}}}]}
    })";
    std::weak_ptr<const Model> weak;
    {
        auto shader = assets->loadShader("shader.bin");
        auto geometry = assets->createGeometry(triangleGeometry());
        ASSERT_TRUE(shader);
        ASSERT_TRUE(geometry);
        publish();
        auto material =
            MaterialBuilder{}.withShader(*shader).withShadowCasting().build();
        ASSERT_TRUE(material);
        auto mesh =
            Mesh::create({{.geometry = *geometry, .material = *material}});
        ASSERT_TRUE(mesh);
        const auto translation = glm::translate(Mat4f{1.0f}, Vec3f{2, 0, 0});
        const auto rotation =
            glm::rotate(Mat4f{1.0f}, glm::radians(90.0f), Vec3f{0, 0, 1});
        const auto child = glm::translate(Mat4f{1.0f}, Vec3f{0, 3, 0});
        auto model = Model::create({
            {.name = "root", .localToParent = translation},
            {.name = "group", .parent = 0, .localToParent = rotation},
            {.name = "child",
             .parent = 1,
             .localToParent = child,
             .mesh = *mesh},
            {.name = "independent root", .mesh = *mesh},
        });
        ASSERT_TRUE(model);
        const auto& bounds = (*model)->bounds();
        EXPECT_NEAR(bounds.min.x, -2.0f, 0.00001f);
        EXPECT_NEAR(bounds.min.y, 0.0f, 0.00001f);
        EXPECT_EQ(bounds.min.z, 0.0f);
        EXPECT_NEAR(bounds.max.x, 1.0f, 0.00001f);
        EXPECT_NEAR(bounds.max.y, 1.0f, 0.00001f);
        EXPECT_EQ(bounds.max.z, 0.0f);
        weak = *model;
        const ShaderParameters identityParameters{
            .blocks = {ShaderParameterBlock::fromValue(
                "transform", TransformParameters{}
            )}
        };
        const ModelDraw duplicateDraw{
            .model = *model, .parameters = identityParameters
        };
        const auto duplicate = RenderRequestBuilder{}
                                   .addView({.target = SurfaceHandle{0}})
                                   .addModel(duplicateDraw)
                                   .build();
        ASSERT_TRUE(duplicate);
        EXPECT_FALSE(proxy.submit(*duplicate));
        const auto singular = glm::scale(Mat4f{1.0f}, Vec3f{0, 1, 1});
        const auto rejected =
            RenderRequestBuilder{}
                .addModel({.model = *model, .modelToWorld = singular})
                .build();
        ASSERT_FALSE(rejected);
        EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);

        const auto first = glm::scale(Mat4f{1.0f}, Vec3f{2, 1, 1});
        const auto second = glm::translate(Mat4f{1.0f}, Vec3f{-5, 0, 0});
        ModelDraw draw{.model = *model, .modelToWorld = first};
        RenderRequestBuilder builder;
        builder.addView({.target = SurfaceHandle{0}}).addModel(draw);
        builder.addDraw(
            {.material = *material, .parameters = identityParameters}
        );
        draw.modelToWorld = second;
        builder.addModel(draw);
        draw = {};
        shader = ShaderRef{};
        geometry = GeometryRef{};
        material->reset();
        mesh->reset();
        model->reset();
        publish();
        EXPECT_FALSE(weak.expired());
        EXPECT_EQ(device.buffers.size(), 2);
        const auto request = builder.build();
        ASSERT_TRUE(request);
        ASSERT_EQ(request->scene.drawGroups.size(), 5);
        const auto firstChild = first * translation * rotation * child;
        const auto secondChild = second * translation * rotation * child;
        const std::array expected{
            firstChild, first, Mat4f{1.0f}, secondChild, second
        };
        for (size_t i = 0; i < expected.size(); ++i) {
            const auto& item = request->scene.drawGroups[i];
            EXPECT_TRUE(item.castsShadows);
            ASSERT_EQ(item.parameters.size(), 1);
            const auto& block = item.parameters.front();
            EXPECT_EQ(block.name, "transform");
            ASSERT_EQ(block.bytes.size(), sizeof(TransformParameters));
            TransformParameters packed;
            std::memcpy(&packed, block.bytes.data(), sizeof(packed));
            EXPECT_EQ(packed.modelToWorld, expected[i]);

            const auto tangent = packed.modelToWorld * Vec4f{1, -1, 0, 0};
            const auto normal = packed.normalToWorld * Vec4f{1, 1, 0, 0};
            EXPECT_NEAR(glm::dot(tangent, normal), 0.0f, 1e-6f);
            if (i == 1) {
                EXPECT_EQ(normal, (Vec4f{0.5f, 1, 0, 0}));
            }
        }
        EXPECT_TRUE(request->scene.drawGroups[2].primitives.empty());
        ASSERT_TRUE(proxy.submit(*request));
    }
    EXPECT_TRUE(weak.expired());
    publish();
    EXPECT_TRUE(device.buffers.empty());
    EXPECT_TRUE(device.shaders.empty());
    EXPECT_EQ(device.recorder.encoder.indexedDraws.size(), 4);
}

TEST_F(Assets, SceneCollectionOwnsSnapshotsThroughEditsAndEntityRemoval) {
    std::ofstream(directory / "shader.bin.json") << R"({
        "entryPoints": [{"stage": "vertex", "name": "vertexMain", "parameters": []}],
        "globalScope": {"parameters": [{"name": "transform", "binding": {"index": 0},
            "type": {"kind": "constantBuffer", "elementVarLayout": {"type": {
                "sizes": [{"kind": "uniform", "value": 128}], "fields": []
            }}}}]}
    })";
    {
        auto shader = assets->loadShader("shader.bin");
        auto geometry = assets->createGeometry(triangleGeometry());
        ASSERT_TRUE(shader);
        ASSERT_TRUE(geometry);
        publish();
        auto material = MaterialBuilder{}.withShader(*shader).build();
        ASSERT_TRUE(material);
        auto mesh =
            Mesh::create({{.geometry = *geometry, .material = *material}});
        ASSERT_TRUE(mesh);
        auto model = Model::create({{.mesh = *mesh}});
        ASSERT_TRUE(model);
        Scene scene;
        const auto firstTransform = glm::translate(Mat4f{1.0f}, Vec3f{1, 0, 0});
        const auto secondTransform =
            glm::translate(Mat4f{1.0f}, Vec3f{-1, 0, 0});
        const auto first = scene.addModel(*model, firstTransform);
        const auto second = scene.createEntity();
        ASSERT_TRUE(first);
        ASSERT_TRUE(second);
        ASSERT_TRUE(first->add<PointLightComponent>());
        ASSERT_TRUE(second->add<ModelComponent>(*model));
        ASSERT_TRUE(second->add<Transform>(secondTransform));
        RenderRequestBuilder builder;
        builder.setScene(scene);
        builder.addView({.target = SurfaceHandle{0}});
        const auto captured = builder.build();
        ASSERT_TRUE(captured);
        ASSERT_EQ(captured->scene.drawGroups.size(), 2);
        ASSERT_EQ(captured->scene.pointLights.size(), 1);
        EXPECT_EQ(
            captured->scene.pointLights.front().position,
            Vec3f{firstTransform[3]}
        );

        ASSERT_TRUE(first->set(Transform{}));
        const auto updated = RenderRequestBuilder{}.setScene(scene).build();
        ASSERT_TRUE(updated);
        ASSERT_EQ(updated->scene.pointLights.size(), 1);
        EXPECT_EQ(updated->scene.pointLights.front().position, Vec3f{0.0f});
        EXPECT_EQ(
            updated->scene.drawGroups.front().parameters.front().bytes,
            ShaderParameterBlock::fromValue("transform", TransformParameters{})
                .bytes
        );
        const auto removed = first->remove<PointLightComponent>();
        ASSERT_TRUE(removed && *removed);
        const auto modelsOnly = RenderRequestBuilder{}.setScene(scene).build();
        ASSERT_TRUE(modelsOnly);
        EXPECT_TRUE(modelsOnly->scene.pointLights.empty());
        EXPECT_EQ(modelsOnly->scene.drawGroups.size(), 2);
        ASSERT_TRUE(first->destroy());
        ASSERT_TRUE(second->destroy());
        const auto empty = RenderRequestBuilder{}.setScene(scene).build();
        ASSERT_TRUE(empty);
        EXPECT_TRUE(empty->scene.drawGroups.empty());
        model->reset();
        mesh->reset();
        material->reset();
        shader = ShaderRef{};
        geometry = GeometryRef{};
        publish();
        EXPECT_EQ(device.buffers.size(), 2);
        const auto request = builder.build();
        ASSERT_TRUE(request);
        ASSERT_EQ(request->scene.drawGroups.size(), 2);
        ASSERT_EQ(request->scene.pointLights.size(), 1);
        EXPECT_EQ(
            request->scene.pointLights.front().position,
            Vec3f{firstTransform[3]}
        );
        for (size_t i = 0; i < request->scene.drawGroups.size(); ++i) {
            EXPECT_EQ(
                request->scene.drawGroups[i].parameters.front().bytes,
                captured->scene.drawGroups[i].parameters.front().bytes
            );
        }
        EXPECT_EQ(
            request->scene.drawGroups[0].parameters.front().bytes,
            ShaderParameterBlock::fromValue(
                "transform", TransformParameters{.modelToWorld = firstTransform}
            )
                .bytes
        );
        EXPECT_EQ(
            request->scene.drawGroups[1].parameters.front().bytes,
            ShaderParameterBlock::fromValue(
                "transform",
                TransformParameters{.modelToWorld = secondTransform}
            )
                .bytes
        );
        ASSERT_TRUE(proxy.submit(*request));
    }
    publish();
    EXPECT_TRUE(device.buffers.empty());
    EXPECT_TRUE(device.shaders.empty());
    EXPECT_EQ(device.recorder.encoder.indexedDraws.size(), 2);
}

TEST(ModelDraw, RejectsMissingModelsNonfiniteAndOverflowingTransforms) {
    EXPECT_FALSE(RenderRequestBuilder{}.addModel({}).build());
    const auto model = Model::create({{}});
    ASSERT_TRUE(model);
    Mat4f invalid{1.0f};
    invalid[0][0] = std::numeric_limits<f32>::quiet_NaN();
    EXPECT_FALSE(
        RenderRequestBuilder{}
            .addModel({.model = *model, .modelToWorld = invalid})
            .build()
    );
    const auto large = Model::create({
        {.localToParent = Mat4f{std::numeric_limits<f32>::max()}},
        {.parent = 0, .localToParent = Mat4f{2.0f}},
    });
    ASSERT_TRUE(large);
    const auto overflow =
        RenderRequestBuilder{}.addModel({.model = *large}).build();
    ASSERT_FALSE(overflow);
    EXPECT_EQ(overflow.error().code(), kc::ErrorCode::invalidArgument);
}

TEST(TransformParameters, ChecksAffineAndInverseRangeWithoutAScaleCutoff) {
    Mat4f projective{1.0f};
    projective[2].w = 1.0f;
    EXPECT_FALSE(TransformParameters::fromModelToWorld(projective));

    Mat4f nonfinite{1.0f};
    nonfinite[3].x = std::numeric_limits<f32>::infinity();
    EXPECT_FALSE(TransformParameters::fromModelToWorld(nonfinite));

    const Mat4f identity{1.0f};
    EXPECT_FALSE(
        TransformParameters::fromModelToWorld(
            glm::scale(identity, Vec3f{1e-39f, 1, 1})
        )
    );

    const auto smallMirrored = TransformParameters::fromModelToWorld(
        glm::scale(identity, Vec3f{-1e-15f, 1e-15f, 1e-15f})
    );
    ASSERT_TRUE(smallMirrored);
    EXPECT_FLOAT_EQ(smallMirrored->normalToWorld[0][0], -1e15f);
    EXPECT_FLOAT_EQ(smallMirrored->normalToWorld[1][1], 1e15f);
}

TEST(RendererProxy, AbandonedSynchronousRepliesBecomeErrors) {
    const auto checkReply = [](auto operation) {
        auto queue = std::make_shared<kc::ThreadSafeQueue<RendererCommand>>();
        RendererProxy proxy{RendererCommandSubmitter{queue}};
        std::jthread discardReply{[queue] { (void)queue->pop(); }};
        const auto r = operation(proxy);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), ErrorCode::invalidFuture);
    };
    checkReply([](RendererProxy& proxy) { return proxy.createShader({}); });
    checkReply([](RendererProxy& proxy) { return proxy.submit({}); });
    checkReply([](RendererProxy& proxy) { return proxy.flushPendingFrames(); });
}

TEST(RenderExecutor, StopBeforeStartAbandonsQueuedReplies) {
    TestDevice device;
    Renderer renderer{{}, device};
    RenderExecutor executor{renderer};
    RendererProxy proxy{executor.createSubmitter()};
    auto shader = proxy.createShaderAsync({});
    ASSERT_TRUE(shader);

    executor.stop();
    ASSERT_EQ(
        shader->wait_for(std::chrono::seconds{0}), std::future_status::ready
    );
    EXPECT_THROW((void)shader->get(), std::future_error);
    EXPECT_TRUE(device.shaders.empty());
    EXPECT_FALSE(proxy.createShaderAsync({}));
    executor.stop();
}

TEST(RenderExecutor, StopDrainsCommandsAndPreservesFrameRetirementOrder) {
    class BlockingDevice : public TestDevice {
       public:
        std::latch shaderStarted{1};
        std::latch finishShader{1};

        Result<ShaderHandle> createShader(
            const ShaderDescription& description
        ) override {
            shaderStarted.count_down();
            finishShader.wait();
            return TestDevice::createShader(description);
        }
    } device;

    Renderer renderer{{}, device};
    RenderExecutor executor{renderer};
    auto submitter = executor.createSubmitter();
    RendererProxy proxy{submitter};
    executor.start();
    auto texture = proxy.createTexture({.width = 1});
    auto sampler = proxy.createSampler({});
    ASSERT_TRUE(texture);
    ASSERT_TRUE(sampler);
    auto shader = proxy.createShaderAsync({});
    ASSERT_TRUE(shader);
    device.shaderStarted.wait();

    // Queue all work behind the blocked command, then close before resuming it.
    auto failedTexture = proxy.createTextureAsync({});
    auto geometry = proxy.createPrimitiveAsync(triangleGeometry());
    RendererSubmit frame{
        .request =
            {.views = {{.target = SurfaceHandle{0}}},
             .resources = {.textures = {*texture}, .samplers = {*sampler}}},
        .path = std::make_shared<const ForwardRenderPath>()
    };
    auto frameReply = frame.completion.get_future();
    const bool frameAccepted = submitter.submit(std::move(frame));
    const auto releaseTexture = proxy.requestTextureRelease(*texture);
    const auto releaseSampler = proxy.requestSamplerRelease(*sampler);
    RendererFlushPendingFrames flush;
    auto flushReply = flush.completion.get_future();
    const bool flushAccepted = submitter.submit(std::move(flush));
    device.busy = true;

    std::jthread resumeOnClosure{[submitter, &device]() mutable {
        while (submitter.submit(RendererNoop{})) {
            std::this_thread::yield();
        }
        device.finishShader.count_down();
    }};
    executor.stop();

    ASSERT_TRUE(failedTexture);
    ASSERT_TRUE(geometry);
    EXPECT_TRUE(frameAccepted);
    EXPECT_TRUE(releaseTexture);
    EXPECT_TRUE(releaseSampler);
    EXPECT_TRUE(flushAccepted);
    ASSERT_EQ(
        shader->wait_for(std::chrono::seconds{0}), std::future_status::ready
    );
    EXPECT_TRUE(shader->get());
    ASSERT_EQ(
        geometry->wait_for(std::chrono::seconds{0}), std::future_status::ready
    );
    EXPECT_TRUE(geometry->get());
    ASSERT_EQ(
        failedTexture->wait_for(std::chrono::seconds{0}),
        std::future_status::ready
    );
    auto failure = failedTexture->get();
    ASSERT_FALSE(failure);
    EXPECT_EQ(failure.error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_EQ(
        frameReply.wait_for(std::chrono::seconds{0}), std::future_status::ready
    );
    EXPECT_TRUE(frameReply.get());
    ASSERT_EQ(
        flushReply.wait_for(std::chrono::seconds{0}), std::future_status::ready
    );
    EXPECT_NO_THROW(flushReply.get());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.samplers.empty());
    EXPECT_EQ(device.buffers.size(), 2);
    EXPECT_EQ(device.recorder.depthAttachments.size(), 1);
    const std::vector<Str> expectedEvents{
        "busy", "submit", "idle", "destroy texture", "idle", "destroy sampler"
    };
    EXPECT_EQ(device.events, expectedEvents);
    EXPECT_FALSE(proxy.createShaderAsync({}));
    executor.stop();
}

TEST_F(Assets, PublishesSharedTriangleQueriesWithDefaultSettings) {
    const Segment3f segment{{0.25f, 0.25f, 1}, {0.25f, 0.25f, -1}};
    const Mat4f matrix{1};
    auto geometry = assets->createGeometry(triangleGeometry());
    ASSERT_TRUE(geometry);
    const auto pending = geometry->prepareQuery(segment, matrix);
    ASSERT_FALSE(pending);
    EXPECT_EQ(pending.error().code(), ErrorCode::assetNotReady);
    auto shared = *geometry;
    geometry = GeometryRef{};
    const auto lines = assets->createGeometry(ProceduralGeometry::wireCube());
    ASSERT_TRUE(lines);
    publish();
    ASSERT_TRUE(lines->bounds());
    const auto lineQuery = lines->prepareQuery(segment, matrix);
    ASSERT_FALSE(lineQuery);
    EXPECT_EQ(lineQuery.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(shared.prepareQuery(segment, matrix, IndexRange{1, 3}));
    const auto query = shared.prepareQuery(segment, matrix);
    ASSERT_TRUE(query);
    const auto hit = query->closestHit();
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->fraction, 0.5f);
    const auto part = shared.prepareQuery(segment, matrix, IndexRange{0, 3});
    ASSERT_TRUE(part);
    ASSERT_TRUE(part->closestHit());
    EXPECT_EQ(part->closestHit()->fraction, hit->fraction);
}

TEST_F(Assets, GeometryPublishesOwnedBytesAndReleasesAfterLastReference) {
    auto data = triangleGeometry();
    const auto vertexBytes = data.vertexData;
    auto geometry = assets->createGeometry(data);
    ASSERT_TRUE(geometry);
    EXPECT_TRUE(geometry->pending());
    EXPECT_EQ(geometry->handle().error().code(), ErrorCode::assetNotReady);
    const auto pendingBounds = geometry->bounds();
    ASSERT_FALSE(pendingBounds);
    EXPECT_EQ(pendingBounds.error().code(), ErrorCode::assetNotReady);
    auto retained = *geometry;
    data.vertexData.clear();
    data.indexData.clear();
    publish();
    ASSERT_TRUE(geometry->handle());
    EXPECT_EQ(geometry->version(), 1);
    ASSERT_TRUE(retained.handle());
    EXPECT_EQ(*retained.handle(), *geometry->handle());
    const auto bounds = retained.bounds();
    ASSERT_TRUE(bounds);
    EXPECT_EQ(bounds->min, (Vec3f{0, 0, 0}));
    EXPECT_EQ(bounds->max, (Vec3f{1, 1, 0}));
    ASSERT_EQ(device.buffers.size(), 2);
    const auto vertex =
        std::ranges::find_if(device.buffers, [](const auto& entry) {
            return entry.second.usage == DeviceBufferUsage::vertexBuffer;
        });
    ASSERT_NE(vertex, device.buffers.end());
    EXPECT_EQ(vertex->second.bytes, vertexBytes);
    geometry = GeometryRef{};
    publish();
    EXPECT_EQ(device.buffers.size(), 2);
    EXPECT_EQ(assets->shutdown().error().code(), ErrorCode::assetInUse);
    retained = GeometryRef{};
    EXPECT_EQ(device.buffers.size(), 2);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.buffers.empty());
    ASSERT_TRUE(assets->shutdown());
    EXPECT_FALSE(assets->createGeometry(triangleGeometry()));
}

TEST_F(Assets, GeometryCreationIsCollectedAfterReferencesDisappear) {
    {
        auto geometry = assets->createGeometry(triangleGeometry());
        ASSERT_TRUE(geometry);
    }
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.buffers.empty());
    EXPECT_EQ(
        device.events,
        (std::vector<Str>{"idle", "destroy buffer", "destroy buffer"})
    );
}

TEST_F(
    Assets, GeometryReportsValidationAndAllocationErrorsWithoutLeakingBuffers
) {
    const auto invalid = assets->createGeometry({});
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);

    auto nonfinite = triangleGeometry();
    const auto position = std::numeric_limits<f32>::infinity();
    std::memcpy(
        nonfinite.vertexData.data() + offsetof(Vertex3, position), &position,
        sizeof(position)
    );
    const auto invalidBounds = assets->createGeometry(nonfinite);
    ASSERT_FALSE(invalidBounds);
    EXPECT_EQ(invalidBounds.error().code(), kc::ErrorCode::invalidArgument);
    publish();
    EXPECT_EQ(device.bufferAttempts, 0);

    device.failIndexBuffer = true;
    auto failed = assets->createGeometry(triangleGeometry());
    ASSERT_TRUE(failed);
    publish();
    ASSERT_FALSE(failed->handle());
    const auto failedBounds = failed->bounds();
    ASSERT_FALSE(failedBounds);
    EXPECT_EQ(failedBounds.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(failed->error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(failed->error().message(), "Injected buffer allocation failure");
    EXPECT_TRUE(device.buffers.empty());
}

TEST(GeometryUpload, RejectsMalformedUploadsBeforeAllocatingBuffers) {
    TestDevice device;
    PrimitivePool pool{device};
    std::vector<GeometryData> invalid;
    invalid.emplace_back();
    auto data = triangleGeometry();
    data.vertexLayout.attributes.clear();
    invalid.push_back(data);
    data = triangleGeometry();
    data.vertexCount = 0;
    invalid.push_back(data);
    data = triangleGeometry();
    data.indexCount = 2;
    invalid.push_back(data);
    data = triangleGeometry();
    data.vertexData.pop_back();
    invalid.push_back(data);
    data = triangleGeometry();
    data.indexData.push_back(Byte{0});
    invalid.push_back(data);
    data = triangleGeometry();
    data.vertexLayout.attributes.front().type = static_cast<ValueType>(-1);
    invalid.push_back(data);
    data = triangleGeometry();
    const u32 outOfRange = data.vertexCount;
    std::memcpy(data.indexData.data(), &outOfRange, sizeof(outOfRange));
    invalid.push_back(data);
    data = triangleGeometry();
    data.vertexCount = std::numeric_limits<u32>::max();
    invalid.push_back(data);
    for (const auto& upload : invalid) {
        const auto primitive = pool.createPrimitive(upload);
        ASSERT_FALSE(primitive);
        EXPECT_EQ(primitive.error().code(), kc::ErrorCode::invalidArgument);
    }
    EXPECT_EQ(device.bufferAttempts, 0);
    EXPECT_TRUE(device.buffers.empty());
}

TEST(GeometryUpload, ValidatesLineUploadAndIndexRangeAlignment) {
    TestDevice device;
    PrimitivePool pool{device};
    auto data = ProceduralGeometry::wireCube();
    const auto uploaded = pool.createPrimitive(data);
    ASSERT_TRUE(uploaded);
    const auto* primitive = pool.getPrimitive(*uploaded);
    ASSERT_NE(primitive, nullptr);
    EXPECT_EQ(primitive->topology, PrimitiveTopology::lines);
    const auto whole = primitive->resolveIndexRange();
    ASSERT_TRUE(whole);
    EXPECT_EQ(*whole, (IndexRange{0, primitive->indexCount}));
    EXPECT_TRUE(primitive->resolveIndexRange(IndexRange{2, 4}));
    EXPECT_FALSE(primitive->resolveIndexRange(IndexRange{1, 4}));
    EXPECT_FALSE(primitive->resolveIndexRange(IndexRange{0, 3}));

    auto oddIndexCount = data;
    oddIndexCount.indexCount -= 1;
    oddIndexCount.indexData.resize(oddIndexCount.indexCount * sizeof(u32));
    const auto malformed = pool.createPrimitive(oddIndexCount);
    ASSERT_FALSE(malformed);
    EXPECT_EQ(malformed.error().code(), kc::ErrorCode::invalidArgument);

    data.topology = static_cast<PrimitiveTopology>(99);
    const auto invalidTopology = pool.createPrimitive(data);
    ASSERT_FALSE(invalidTopology);
    EXPECT_EQ(invalidTopology.error().code(), kc::ErrorCode::invalidArgument);
    pool.destroyPrimitive(*uploaded);
}

TEST(GeometryUpload, CleansUpPartialCreationAndRemovesDestroyedRecords) {
    TestDevice device;
    PrimitivePool pool{device};
    device.failVertexBuffer = true;
    EXPECT_FALSE(pool.createPrimitive(triangleGeometry()));
    EXPECT_TRUE(device.buffers.empty());
    device.failVertexBuffer = false;
    device.failIndexBuffer = true;
    EXPECT_FALSE(pool.createPrimitive(triangleGeometry()));
    EXPECT_TRUE(device.buffers.empty());
    device.failIndexBuffer = false;
    device.throwOnIndexBuffer = true;
    EXPECT_THROW(pool.createPrimitive(triangleGeometry()), std::bad_alloc);
    EXPECT_TRUE(device.buffers.empty());
    device.throwOnIndexBuffer = false;
    const auto primitive = pool.createPrimitive(triangleGeometry());
    ASSERT_TRUE(primitive);
    ASSERT_NE(pool.getPrimitive(*primitive), nullptr);
    ASSERT_EQ(device.buffers.size(), 2);
    pool.destroyPrimitive(*primitive);
    EXPECT_EQ(pool.getPrimitive(*primitive), nullptr);
    EXPECT_TRUE(device.buffers.empty());
    const auto events = device.events;
    pool.destroyPrimitive(*primitive);
    EXPECT_EQ(device.events, events);
    const auto next = pool.createPrimitive(triangleGeometry());
    ASSERT_TRUE(next);
    EXPECT_NE(*primitive, *next);
    EXPECT_EQ(pool.getPrimitive(*primitive), nullptr);
    pool.destroyPrimitive(*next);
}

TEST(GeometryUpload, AcceptsMixedPackedFloatVectors) {
    TestDevice device;
    PrimitivePool pool{device};
    auto data = triangleGeometry();
    constexpr u32 packedStride = (2 + 3 + 4) * sizeof(f32);
    data.vertexLayout = {
        packedStride,
        {{0, ValueType::f32_2x1, 0},
         {1, ValueType::f32_3x1, 8},
         {2, ValueType::f32_4x1, 20}}
    };
    data.vertexData.resize(data.vertexCount * packedStride);
    const auto primitive = pool.createPrimitive(data);
    ASSERT_TRUE(primitive);
    ASSERT_NE(pool.getPrimitive(*primitive), nullptr);
    EXPECT_EQ(pool.getPrimitive(*primitive)->vertexLayout, data.vertexLayout);
    EXPECT_EQ(device.buffers.size(), 2);
    pool.destroyPrimitive(*primitive);
    EXPECT_TRUE(device.buffers.empty());
}

TEST(GeometryUpload, RejectsUnsupportedFormatsBeforeAllocatingBuffers) {
    TestDevice device;
    PrimitivePool pool{device};
    for (auto format :
         {ValueType::u8, ValueType::u16, ValueType::u32, ValueType::u64,
          ValueType::f32, ValueType::f32_4x4}) {
        auto data = triangleGeometry();
        data.vertexLayout = {
            u32(LayoutHelper::valueTypeSize(format)), {{0, format, 0}}
        };
        data.vertexData.resize(
            data.vertexCount * LayoutHelper::valueTypeSize(format)
        );
        const auto primitive = pool.createPrimitive(data);
        ASSERT_FALSE(primitive);
        EXPECT_EQ(primitive.error().code(), kc::ErrorCode::invalidArgument);
    }
    EXPECT_EQ(device.bufferAttempts, 0);
}

TEST(GeometryUpload, RejectsInvalidExplicitLayoutsBeforeAllocatingBuffers) {
    TestDevice device;
    PrimitivePool pool{device};
    const auto valid = Vertex3::layout();
    std::vector<VertexLayout> invalid;
    for (auto stride : {0u, 2u, maxVertexStride + 4}) {
        auto layout = valid;
        layout.stride = stride;
        invalid.push_back(layout);
    }
    auto layout = valid;
    layout.attributes[0].location = maxVertexAttributes;
    invalid.push_back(layout);
    layout = valid;
    layout.attributes[1].location = layout.attributes[0].location;
    invalid.push_back(layout);
    for (auto offset : {1u, valid.stride, std::numeric_limits<u32>::max()}) {
        layout = valid;
        layout.attributes[0].offset = offset;
        invalid.push_back(layout);
    }
    for (const auto& badLayout : invalid) {
        auto data = triangleGeometry();
        data.vertexLayout = badLayout;
        const auto primitive = pool.createPrimitive(data);
        ASSERT_FALSE(primitive);
        EXPECT_EQ(primitive.error().code(), kc::ErrorCode::invalidArgument);
    }
    EXPECT_EQ(device.bufferAttempts, 0);
}

TEST(RenderViews, MixedShadersSelectSharedBlocksPerView) {
    TestDevice device;
    Renderer renderer{{}, device};
    ShaderDescription description{
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_3x1}},
        .uniforms = {{0, sizeof(u32), "camera"}},
    };
    const auto unlit = renderer.createShader(description);
    description.uniforms.push_back({1, sizeof(Vec4f), "light"});
    const auto lit = renderer.createShader(description);
    const auto primitive = renderer.createPrimitive(triangleGeometry());
    ASSERT_TRUE(unlit);
    ASSERT_TRUE(lit);
    ASSERT_TRUE(primitive);

    const auto light =
        ShaderParameterBlock::fromValue("light", Vec4f{0.0f, 0.0f, 1.0f, 1.0f});
    const auto firstCamera = ShaderParameterBlock::fromValue("camera", u32{42});
    const auto secondCamera = ShaderParameterBlock::fromValue("camera", u32{7});
    const DrawGroup litItem{
        .primitives = {{.primitive = *primitive}}, .shader = *lit
    };
    const DrawGroup unlitItem{
        .primitives = {{.primitive = *primitive}}, .shader = *unlit
    };
    const RenderRequest request{
        .scene = {.drawGroups = {litItem, unlitItem}},
        .views = {
            {.target = SurfaceHandle{0}, .parameters = {firstCamera, light}},
            {.target = SurfaceHandle{1}, .parameters = {secondCamera, light}},
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    const auto& encoder = device.recorder.encoder;
    EXPECT_EQ(encoder.indexedDraws.size(), 4);
    const auto& bindings = encoder.parameterBindings;
    ASSERT_EQ(bindings.size(), 4);
    for (size_t i = 0; i < request.views.size(); ++i) {
        const auto& litBlocks = bindings[2 * i];
        const auto& unlitBlocks = bindings[2 * i + 1];
        const auto& camera = request.views[i].parameters.front();
        ASSERT_EQ(litBlocks.size(), 2);
        ASSERT_EQ(unlitBlocks.size(), 1);
        EXPECT_EQ(litBlocks[0].bytes, camera.bytes);
        EXPECT_EQ(litBlocks[1].bytes, light.bytes);
        EXPECT_EQ(unlitBlocks[0].bytes, camera.bytes);
    }
}

TEST(RendererPipeline, UsesResolvedFormatsAndReusesPipelinesAcrossViews) {
    TestDevice device;
    Renderer renderer{{}, device};
    const auto geometry = renderer.createPrimitive(triangleGeometry());
    const auto shader = renderer.createShader({
        .byteCode = Bytes{'A'},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_3x1}},
    });
    ASSERT_TRUE(geometry);
    ASSERT_TRUE(shader);
    RenderRequest request;
    request.scene.drawGroups.push_back(
        {.primitives = {{.primitive = *geometry}}, .shader = *shader}
    );
    request.views = {
        {.target = SurfaceHandle{0}}, {.target = SurfaceHandle{1}}
    };
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    ASSERT_EQ(device.recorder.depthAttachments.size(), 2);
    for (const auto& attachment : device.recorder.depthAttachments) {
        ASSERT_TRUE(attachment);
        EXPECT_EQ(attachment->format, DepthFormat::depth32float);
        EXPECT_FLOAT_EQ(attachment->clearDepth, 1.0f);
    }
    ASSERT_EQ(device.pipelineDescriptions.size(), 1);
    const auto& pipeline = device.pipelineDescriptions.front();
    const auto& depth = pipeline.depth;
    EXPECT_EQ(pipeline.attachmentFormats.color, TextureFormat::bgra8unorm);
    EXPECT_EQ(pipeline.attachmentFormats.depth, DepthFormat::depth32float);
    EXPECT_EQ(depth.compare, DepthCompare::less);
    EXPECT_TRUE(depth.writeEnabled);
    request.clearColor = Vec4f{0.25f, 0.5f, 0.75f, 1.0f};
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    EXPECT_EQ(device.pipelineCount, 1);

    device.recorder.resolvedColorFormat = TextureFormat::bgra8unormSrgb;
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    ASSERT_EQ(device.pipelineDescriptions.size(), 2);
    EXPECT_EQ(
        device.pipelineDescriptions.back().attachmentFormats.color,
        TextureFormat::bgra8unormSrgb
    );

    device.recorder.resolvedColorFormat = TextureFormat::bgra8unorm;
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    EXPECT_EQ(device.pipelineDescriptions.size(), 2);

    device.recorder.resolvedColorFormat.reset();
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    ASSERT_EQ(device.pipelineDescriptions.size(), 3);
    const auto& depthOnly = device.pipelineDescriptions.back();
    EXPECT_FALSE(depthOnly.attachmentFormats.color);
    EXPECT_EQ(depthOnly.attachmentFormats.depth, DepthFormat::depth32float);
    EXPECT_EQ(device.recorder.encoder.indexedDraws.size(), 10);
}

TEST(GeometryLayout, ReusesExtraAttributesAndCachesEachPhysicalLayout) {
    TestDevice device;
    Renderer renderer{{}, device};
    auto data = triangleGeometry();
    const auto first = renderer.createPrimitive(data);
    ASSERT_TRUE(first);
    data.vertexLayout.stride += sizeof(f32);
    for (auto& attribute : data.vertexLayout.attributes) {
        attribute.offset += sizeof(f32);
    }
    data.vertexData.resize(data.vertexCount * data.vertexLayout.stride);
    const auto padded = renderer.createPrimitive(data);
    ASSERT_TRUE(padded);
    const auto shader = renderer.createShader(
        {.byteCode = Bytes{'A'},
         .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_3x1}}}
    );
    ASSERT_TRUE(shader);
    RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives =
                       {{.primitive = *first},
                        {.primitive = *padded},
                        {.primitive = *first}},
                   .shader = *shader}}},
        .views = {{.target = SurfaceHandle{0}}},
    };
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    ASSERT_EQ(device.pipelineDescriptions.size(), 2);
    EXPECT_EQ(device.pipelineDescriptions[0].vertexLayout, Vertex3::layout());
    EXPECT_EQ(device.pipelineDescriptions[1].vertexLayout, data.vertexLayout);
    EXPECT_EQ(device.pipelineDescriptions[0].shader, *shader);
    EXPECT_EQ(device.pipelineDescriptions[1].shader, *shader);
    EXPECT_EQ(device.recorder.encoder.parameterBindings.size(), 1);
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    EXPECT_EQ(device.pipelineCount, 2);
    EXPECT_EQ(device.recorder.encoder.parameterBindings.size(), 2);

    for (auto input :
         {VertexInput{3, ValueType::f32_3x1},
          VertexInput{0, ValueType::f32_4x1}}) {
        device.shaders.at(*shader).vertexInputs = ShaderVertexInputs{input};
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
    }
    renderer.destroyPrimitive(*first);
    renderer.destroyPrimitive(*padded);
    renderer.destroyShader(*shader);
}

TEST(
    GeometryLifetime,
    DrainsAcceptedFramesBeforeReleasingBuffersAndRejectsStaleUses
) {
    TestDevice device;
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(triangleGeometry());
    const auto shader = renderer.createShader(
        {.byteCode = Bytes{'A'},
         .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_3x1}}}
    );
    ASSERT_TRUE(primitive);
    ASSERT_TRUE(shader);
    RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = *shader}}},
        .views = {{.target = SurfaceHandle{0}}},
    };
    auto stale = request;
    ++stale.scene.drawGroups.front().primitives.front().primitive.generation;
    EXPECT_FALSE(renderer.submit(stale));
    ASSERT_TRUE(renderer.submit(request));
    device.busy = true;
    ASSERT_EQ(renderer.processPendingFrame(), FrameProgress::slotBusy);
    EXPECT_EQ(device.events, (std::vector<Str>{"busy"}));
    renderer.destroyPrimitive(*primitive);
    EXPECT_EQ(
        device.events, (std::vector<Str>{
                           "busy", "create pipeline", "submit", "idle",
                           "destroy buffer", "destroy buffer"
                       })
    );
    EXPECT_TRUE(device.buffers.empty());
    const auto rejected = renderer.submit(request);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().message(), "Invalid primitive dependency");
    const auto events = device.events;
    renderer.destroyPrimitive(*primitive);
    EXPECT_EQ(device.events, events);
}

TEST(GeometryRanges, RejectsInvalidRangesBeforeAcceptingFrames) {
    TestDevice device;
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(quadGeometry());
    const auto shader = renderer.createShader(
        {.byteCode = Bytes{'A'}, .vertexInputs = ShaderVertexInputs{}}
    );
    ASSERT_TRUE(primitive);
    ASSERT_TRUE(shader);
    RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = *shader}}},
        .views = {{.target = SurfaceHandle{0}}},
    };
    for (const auto range :
         {IndexRange{0, 0}, IndexRange{1, 3}, IndexRange{0, 2},
          IndexRange{6, 3}, IndexRange{3, 6},
          IndexRange{std::numeric_limits<u32>::max(), 3},
          IndexRange{3, std::numeric_limits<u32>::max()}}) {
        request.scene.drawGroups.front().primitives.front().indexRange = range;
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            renderer.processPendingFrame(), FrameProgress::noPendingFrame
        );
    }
    EXPECT_EQ(device.pipelineCount, 0);
    renderer.destroyPrimitive(*primitive);
    renderer.destroyShader(*shader);
}

TEST(GeometryRanges, SharesBuffersAcrossMaterialsAndRetainsAcceptedSections) {
    TestDevice device;
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(quadGeometry());
    const auto shader = renderer.createShader({
        .byteCode = Bytes{'A'},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_3x1}},
        .uniforms = {{0, sizeof(u32), "surface"}},
    });
    ASSERT_TRUE(primitive);
    ASSERT_TRUE(shader);
    const auto left = ShaderParameterBlock::fromValue("surface", u32{3});
    const auto right = ShaderParameterBlock::fromValue("surface", u32{9});
    RenderRequest request{
        .scene =
            {.drawGroups =
                 {
                     {.primitives =
                          {{.primitive = *primitive,
                            .indexRange = IndexRange{0, 3}}},
                      .shader = *shader,
                      .parameters = {left}},
                     {.primitives =
                          {{.primitive = *primitive,
                            .indexRange = IndexRange{3, 3}}},
                      .shader = *shader,
                      .parameters = {right}},
                 }},
        .views = {{.target = SurfaceHandle{0}}, {.target = SurfaceHandle{1}}},
    };
    const auto submitted = request;
    ASSERT_TRUE(renderer.submit(request));
    device.busy = true;
    renderer.processPendingFrame();
    EXPECT_TRUE(device.recorder.encoder.indexedDraws.empty());
    request.scene.drawGroups.clear();
    renderer.destroyPrimitive(*primitive);

    const auto& encoder = device.recorder.encoder;
    EXPECT_EQ(
        encoder.indexedDraws,
        (std::vector<IndexRange>{{0, 3}, {3, 3}, {0, 3}, {3, 3}})
    );
    ASSERT_EQ(encoder.indexBindings.size(), 4);
    for (const auto& binding : encoder.indexBindings) {
        EXPECT_EQ(binding.handle, encoder.indexBindings.front().handle);
        EXPECT_EQ(binding.offset, 0);
    }
    ASSERT_EQ(encoder.parameterBindings.size(), 4);
    EXPECT_EQ(encoder.parameterBindings[0].front().bytes, left.bytes);
    EXPECT_EQ(encoder.parameterBindings[1].front().bytes, right.bytes);
    EXPECT_EQ(device.bufferAttempts, 2);
    EXPECT_EQ(std::ranges::count(device.events, "destroy buffer"), 2);
    EXPECT_TRUE(device.buffers.empty());
    EXPECT_FALSE(renderer.submit(submitted));
    renderer.destroyShader(*shader);
}

TEST_F(Assets, ReusesPendingShaderPathsAndPublishesToEveryReference) {
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    EXPECT_TRUE(shader->pending());
    EXPECT_EQ(shader->version(), 0);
    EXPECT_EQ(shader->handle().error().code(), ErrorCode::assetNotReady);

    std::filesystem::remove(directory / "shader.bin");
    auto same = assets->loadShader("./shader.bin");
    ASSERT_TRUE(same);
    EXPECT_EQ(*shader, *same);
    publish();
    EXPECT_FALSE(shader->pending());
    EXPECT_EQ(shader->version(), 1);
    ASSERT_TRUE(shader->handle());
    EXPECT_EQ(*shader->handle(), *same->handle());
    EXPECT_EQ(device.shaders.size(), 1);
}

TEST_F(Assets, PreservesSymlinkParentPathsForLoadingAndReloading) {
    const auto pack = directory / "pack";
    std::filesystem::create_directories(pack / "nested");
    std::filesystem::create_directory_symlink(
        pack / "nested", directory / "link"
    );
    std::ofstream(pack / "shader.bin", std::ios::binary).put('B');
    std::filesystem::copy_file(
        directory / "shader.bin.json", pack / "shader.bin.json"
    );

    auto linked = assets->loadShader("link/../shader.bin");
    auto root = assets->loadShader("shader.bin");
    auto same = assets->loadShader("./link//.././shader.bin");
    auto absolute = assets->loadShader(
        kc::Path::join(cfg.paths.assets, "link/../shader.bin")
    );
    ASSERT_TRUE(linked);
    ASSERT_TRUE(root);
    ASSERT_TRUE(same);
    ASSERT_TRUE(absolute);
    EXPECT_EQ(*linked, *same);
    EXPECT_EQ(*linked, *absolute);
    EXPECT_NE(*linked, *root);
    publish();
    EXPECT_EQ(device.shaders.at(*linked->handle()).byteCode, Bytes{'B'});
    EXPECT_EQ(device.shaders.at(*root->handle()).byteCode, Bytes{'A'});

    std::ofstream(pack / "shader.bin", std::ios::binary).put('C');
    ASSERT_TRUE(linked->reload());
    publish();
    EXPECT_EQ(device.shaders.at(*same->handle()).byteCode, Bytes{'C'});
    EXPECT_EQ(device.shaders.at(*root->handle()).byteCode, Bytes{'A'});
}

TEST_F(Assets, CleansUpOnlyAfterTheLastReferenceAndAnUpdate) {
    auto image = makeCheckerboard(4, 2);
    ASSERT_TRUE(image);
    auto texture = assets->createTexture(*image);
    ASSERT_TRUE(texture);
    auto retained = *texture;
    publish();
    const auto handle = *texture->handle();
    texture = TextureRef{};
    publish();
    EXPECT_TRUE(device.textures.contains(handle));
    retained = TextureRef{};
    EXPECT_TRUE(device.textures.contains(handle));
    publish();
    EXPECT_FALSE(device.textures.contains(handle));
}

TEST_F(Assets, CollectsCreationResultsAfterReferencesDisappear) {
    {
        auto texture = assets->createTexture(*makeCheckerboard(4, 2));
        ASSERT_TRUE(texture);
        EXPECT_TRUE(texture->pending());
    }
    publish();
    EXPECT_TRUE(device.textures.empty());
    EXPECT_EQ(device.events, (std::vector<Str>{"idle", "destroy texture"}));
}

TEST_F(Assets, TextureReplacementPreservesIdentityAndPublishesOnlyOnSuccess) {
    auto texture = assets->createTexture(*makeCheckerboard(4, 2));
    ASSERT_TRUE(texture);
    auto same = *texture;
    publish();
    const auto original = *texture->handle();
    auto image = makeCheckerboard(8, 2);
    ASSERT_TRUE(texture->replace(*image));
    image->pixels.clear();
    EXPECT_TRUE(texture->pending());
    EXPECT_EQ(*same.handle(), original);
    EXPECT_EQ(same.version(), 1);
    EXPECT_EQ(texture->replace(*image).error().code(), ErrorCode::assetBusy);
    publish();
    EXPECT_EQ(*texture, same);
    EXPECT_EQ(same.version(), 2);
    EXPECT_NE(*same.handle(), original);
    EXPECT_FALSE(device.textures.contains(original));
    EXPECT_EQ(device.textures.at(*same.handle()).width, 8);
    EXPECT_FALSE(device.textures.at(*same.handle()).pixels.empty());

    const auto replacement = *same.handle();
    ASSERT_TRUE(texture->replace({}));
    publish();
    EXPECT_EQ(*same.handle(), replacement);
    EXPECT_EQ(same.version(), 2);
    EXPECT_EQ(same.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(same.pending());
    ASSERT_TRUE(texture->replace(*makeCheckerboard(4, 1)));
    publish();
    EXPECT_EQ(same.version(), 3);
    EXPECT_FALSE(same.error().valid());
}

TEST_F(Assets, FailedInitialCreationCanBeRetriedThroughReplacement) {
    auto texture = assets->createTexture({});
    ASSERT_TRUE(texture);
    publish();
    EXPECT_FALSE(texture->pending());
    EXPECT_EQ(texture->version(), 0);
    EXPECT_EQ(texture->handle().error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_TRUE(texture->replace(*makeCheckerboard(4, 2)));
    publish();
    EXPECT_TRUE(texture->handle());
    EXPECT_EQ(texture->version(), 1);
}

TEST_F(Assets, BaseColorMaterialRejectsCubemaps) {
    const auto cube = assets->createTexture({
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(cubeFaceCount * rgba16floatBytesPerPixel),
        .shape = TextureShape::cube,
    });
    const auto shader = assets->loadShader("shader.bin");
    const auto sampler = assets->createSampler({});
    ASSERT_TRUE(cube);
    ASSERT_TRUE(shader);
    ASSERT_TRUE(sampler);
    publish();

    const auto material = MaterialBuilder{}
                              .withShader(*shader)
                              .withBaseColorTexture(*cube, *sampler)
                              .build();
    ASSERT_FALSE(material);
    EXPECT_EQ(material.error().message(), "Base color requires a 2D texture");
}

TEST_F(Assets, CubemapReplacementPreservesTextureShape) {
    TextureUploadData cube{
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(cubeFaceCount * rgba16floatBytesPerPixel),
        .shape = TextureShape::cube,
    };
    auto texture = assets->createTexture(cube);
    ASSERT_TRUE(texture);
    publish();
    const auto original = texture->handle();
    ASSERT_TRUE(original);
    const auto rejected = texture->replace(*makeCheckerboard(4, 2));
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(texture->pending());
    const auto retained = texture->handle();
    ASSERT_TRUE(retained);
    EXPECT_EQ(*retained, *original);

    cube.pixels.front() = 32;
    ASSERT_TRUE(texture->replace(cube));
    bool isCube = false;
    std::jthread reader{[&] { isCube = texture->isCube(); }};
    reader.join();
    EXPECT_TRUE(isCube);
    publish();
    const auto replacement = texture->handle();
    ASSERT_TRUE(replacement);
    EXPECT_NE(*replacement, *original);
    EXPECT_EQ(device.textures.at(*replacement).pixels, cube.pixels);
    EXPECT_FALSE(device.textures.contains(*original));
}

TEST_F(Assets, SettingAnotherScenePreservesExplicitDraws) {
    const auto shader = assets->loadShader("shader.bin");
    const auto geometry = assets->createGeometry(triangleGeometry());
    ASSERT_TRUE(shader);
    ASSERT_TRUE(geometry);
    publish();
    const auto material = MaterialBuilder{}.withShader(*shader).build();
    ASSERT_TRUE(material);
    const auto model = Model::fromGeometry(*geometry, *material);
    ASSERT_TRUE(model);

    Scene first;
    ASSERT_TRUE(first.addModel(*model));
    RenderRequestBuilder builder;
    const auto placement = glm::translate(Mat4f{1.0f}, Vec3f{2.0f, 0.0f, 0.0f});
    builder.addModel({.model = *model, .modelToWorld = placement})
        .setScene(first);
    const auto original = builder.build();
    ASSERT_TRUE(original);
    ASSERT_EQ(original->scene.drawGroups.size(), 2);

    Scene second;
    const auto replacement = builder.setScene(second).build();
    ASSERT_TRUE(replacement);
    ASSERT_EQ(replacement->scene.drawGroups.size(), 1);
    ASSERT_EQ(replacement->scene.drawGroups.front().parameters.size(), 1);
    ASSERT_EQ(original->scene.drawGroups.back().parameters.size(), 1);
    EXPECT_EQ(
        replacement->scene.drawGroups.front().parameters.front().bytes,
        original->scene.drawGroups.back().parameters.front().bytes
    );
}

TEST_F(Assets, LoadsTextureUsingThePathExtension) {
    std::ofstream panorama(directory / "sky.hdr", std::ios::binary);
    panorama << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
    constexpr char pixels[8]{};
    panorama.write(pixels, sizeof(pixels));
    panorama.close();

    const auto texture = assets->loadTexture("sky.hdr");
    ASSERT_TRUE(texture);
    publish();
    ASSERT_TRUE(texture->handle());
    EXPECT_TRUE(texture->isCube());
    const auto unsupported = assets->loadTexture("sky.unknown");
    ASSERT_FALSE(unsupported);
    EXPECT_EQ(unsupported.error().code(), kc::ErrorCode::invalidArgument);
}

TEST_F(Assets, LoadsRadianceAndDiffuseIrradianceFromOneEnvironmentMap) {
    std::ofstream panorama(directory / "sky.hdr", std::ios::binary);
    panorama << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
    constexpr std::array<Byte, 8> pixels{2, 4, 8, 136, 2, 4, 8, 136};
    panorama.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
    panorama.close();

    const auto environment = assets->loadEnvironmentMap("sky.hdr");
    ASSERT_TRUE(environment) << environment.error().message();
    publish();
    ASSERT_TRUE(environment->radiance.handle());
    EXPECT_TRUE(environment->radiance.isCube());
    const auto& dc = environment->diffuseIrradiance.coefficients[0];
    EXPECT_GT(dc.r, 0.0f);
    EXPECT_FLOAT_EQ(dc.g, 2.0f * dc.r);
    EXPECT_FLOAT_EQ(dc.b, 4.0f * dc.r);
}

TEST_F(Assets, ProjectPanoramaReplacementAndLightingRoundTrip) {
    writeSkyShader();
    const kc::FileSystem files;
    const auto project = kc::Path::join(cfg.paths.assets, "project");
    ASSERT_TRUE(files.createDirectory(project));
    const auto warm = kc::Path::join(project, "warm.hdr");
    const auto cool = kc::Path::join(project, "cool.hdr");
    const auto writeHdr = [&](const kc::Path& path, std::array<Byte, 8> bytes) {
        Str hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
        hdr.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return files.writeFile(path, hdr);
    };
    ASSERT_TRUE(writeHdr(warm, {8, 4, 2, 136, 8, 4, 2, 136}));
    ASSERT_TRUE(writeHdr(cool, {2, 4, 8, 136, 2, 4, 8, 136}));
    const auto warmGuid = AssetGuid::parse("00000000000000000000000000000001");
    const auto coolGuid = AssetGuid::parse("00000000000000000000000000000002");
    ASSERT_TRUE(warmGuid && coolGuid);
    auto warmPath = warm;
    const AssetLookup lookup = [&](const AssetGuid& guid,
                                   AssetKind expected) -> Result<kc::Path> {
        EXPECT_EQ(expected, AssetKind::panorama);
        if (guid == *warmGuid) {
            return warmPath;
        }
        if (guid == *coolGuid) {
            return cool;
        }
        return Error::unexpected(
            kc::ErrorCode::fileNotFound, "Unknown panorama"
        );
    };
    Scene scene;
    SceneResourceLoader loader{*assets, lookup};
    const auto assign = [&](const Str& key, const AssetGuid& guid,
                            DisplacedEnvironment policy) -> Result<bool> {
        auto batch = loader.load(
            {{key, PanoramaAssetResource{guid, "shader.bin"}}},
            scene.resources()
        );
        if (not batch) {
            return Error::unexpected(batch.error());
        }
        return scene.replaceEnvironment(
            PreparedEnvironment{key, std::move(*batch)}, policy
        );
    };

    EXPECT_FALSE(assets->loadEnvironmentMap({}, *warmGuid));
    ASSERT_TRUE(assign("warm", *warmGuid, DisplacedEnvironment::retain));
    EXPECT_EQ(scene.resources().findPanoramaKey(*warmGuid), Opt<Str>{"warm"});
    EXPECT_FALSE(scene.resources().findPanoramaKey(*coolGuid));
    EXPECT_FALSE(scene.resources().findModel(*warmGuid));
    EXPECT_TRUE(scene.usesPanoramaLighting());
    EXPECT_GT(
        scene.diffuseIrradiance().coefficients[0].r,
        scene.diffuseIrradiance().coefficients[0].b
    );
    const auto snapshot = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(
        snapshot->scene.diffuseIrradiance.coefficients,
        scene.diffuseIrradiance().coefficients
    );
    EXPECT_TRUE(
        std::holds_alternative<SkyboxBackground>(snapshot->scene.background)
    );

    auto output = kc::Path::join(project, "saved.scene");
    ASSERT_TRUE(SceneSerializer::save(scene, output));
    warmPath = kc::Path::join(project, "moved.hdr");
    ASSERT_TRUE(files.rename(warm, warmPath));
    ASSERT_TRUE(writeHdr(warmPath, {2, 4, 8, 136, 2, 4, 8, 136}));
    SceneSerializer serializer{*assets, lookup};
    {
        auto restored = serializer.load(output);
        ASSERT_TRUE(restored) << restored.error().message();
        EXPECT_TRUE((*restored)->usesPanoramaLighting());
        EXPECT_GT(
            (*restored)->diffuseIrradiance().coefficients[0].b,
            (*restored)->diffuseIrradiance().coefficients[0].r
        );
    }
    // Both registered and prepared panoramas must survive shader revalidation.
    {
        const auto box = scene.resources().skybox("warm");
        ASSERT_TRUE(box);
        auto prepared = loader.load(
            {{"cool", PanoramaAssetResource{*coolGuid, "shader.bin"}}},
            scene.resources()
        );
        ASSERT_TRUE(prepared);
        const auto lighting = scene.diffuseIrradiance().coefficients;
        auto shader = box->shader;
        writeShader('B');
        ASSERT_TRUE(shader.reload());
        publish();
        EXPECT_FALSE(scene.replaceEnvironment(
            PreparedEnvironment{"cool", std::move(*prepared)},
            DisplacedEnvironment::retireUnusedProjectPanorama
        ));
        EXPECT_EQ(std::get<Skybox>(scene.background()), *box);
        EXPECT_EQ(scene.diffuseIrradiance().coefficients, lighting);
        EXPECT_EQ(scene.resources().descriptions().size(), 1u);
        EXPECT_FALSE(scene.resources().findPanoramaKey(*coolGuid));
        EXPECT_FALSE(
            scene.replaceEnvironment(Str{"warm"}, DisplacedEnvironment::retain)
        );
        EXPECT_FALSE(serializer.load(output));
        EXPECT_TRUE(scene.usesPanoramaLighting());
        writeSkyShader();
        ASSERT_TRUE(shader.reload());
        publish();
    }

    const auto duplicate = loader.load(
        {{"model", ModelAssetResource{*warmGuid, "shader.bin"}}},
        scene.resources()
    );
    EXPECT_FALSE(duplicate);
    EXPECT_FALSE(scene.replaceEnvironment(
        Str{"unknown"}, DisplacedEnvironment::retireUnusedProjectPanorama
    ));
    const auto previous = scene.diffuseIrradiance().coefficients;
    device.failTextureCreation = true;
    EXPECT_FALSE(assign(
        "cool", *coolGuid, DisplacedEnvironment::retireUnusedProjectPanorama
    ));
    device.failTextureCreation = false;
    EXPECT_EQ(scene.diffuseIrradiance().coefficients, previous);
    EXPECT_EQ(scene.resources().descriptions().size(), 1u);
    EXPECT_TRUE(scene.resources().skybox("warm"));

    ASSERT_TRUE(assign(
        "cool", *coolGuid, DisplacedEnvironment::retireUnusedProjectPanorama
    ));
    EXPECT_FALSE(scene.resources().skybox("warm"));
    EXPECT_FALSE(scene.resources().findPanoramaKey(*warmGuid));
    EXPECT_EQ(scene.resources().findPanoramaKey(*coolGuid), Opt<Str>{"cool"});
    EXPECT_GT(
        scene.diffuseIrradiance().coefficients[0].b,
        scene.diffuseIrradiance().coefficients[0].r
    );
    ASSERT_TRUE(files.remove(warmPath));
    const auto coolBox = scene.resources().skybox("cool");
    ASSERT_TRUE(coolBox);
    ASSERT_TRUE(scene.setSkybox(*coolBox));
    EXPECT_TRUE(scene.usesPanoramaLighting());
    const DiffuseIrradiance independent = scene.diffuseIrradiance();
    ASSERT_TRUE(scene.clearSkybox());
    EXPECT_FALSE(scene.usesPanoramaLighting());
    EXPECT_EQ(scene.diffuseIrradiance().coefficients, independent.coefficients);
    EXPECT_TRUE(scene.resources().skybox("cool"));
    ASSERT_TRUE(
        scene.replaceEnvironment(Str{"cool"}, DisplacedEnvironment::retain)
    );
    EXPECT_TRUE(scene.usesPanoramaLighting());
    const auto identical =
        scene.replaceEnvironment(Str{"cool"}, DisplacedEnvironment::retain);
    ASSERT_TRUE(identical);
    EXPECT_FALSE(*identical);
    ASSERT_TRUE(scene.setDiffuseIrradiance(independent));
    ASSERT_TRUE(SceneSerializer::save(scene, output));
    {
        auto restored = serializer.load(output);
        ASSERT_TRUE(restored);
        EXPECT_FALSE((*restored)->usesPanoramaLighting());
        ASSERT_TRUE((*restored)->replaceEnvironment(
            ClearBackground{}, DisplacedEnvironment::retireUnusedProjectPanorama
        ));
        EXPECT_EQ(
            (*restored)->diffuseIrradiance().coefficients,
            independent.coefficients
        );
    }

    ASSERT_TRUE(scene.clearDiffuseIrradiance());
    ASSERT_TRUE(SceneSerializer::save(scene, output));
    {
        auto restored = serializer.load(output);
        ASSERT_TRUE(restored) << restored.error().message();
        EXPECT_FALSE((*restored)->usesPanoramaLighting());
        EXPECT_EQ(
            (*restored)->diffuseIrradiance().coefficients,
            DiffuseIrradiance{}.coefficients
        );
    }
    ASSERT_TRUE(
        scene.replaceEnvironment(Str{"cool"}, DisplacedEnvironment::retain)
    );
    EXPECT_TRUE(scene.usesPanoramaLighting());
    ASSERT_TRUE(scene.replaceEnvironment(
        ClearBackground{}, DisplacedEnvironment::retireUnusedProjectPanorama
    ));
    EXPECT_TRUE(scene.resources().descriptions().empty());
    EXPECT_EQ(
        scene.diffuseIrradiance().coefficients, DiffuseIrradiance{}.coefficients
    );
    EXPECT_TRUE(files.remove(cool));
    ASSERT_TRUE(SceneSerializer::save(scene, output));
    EXPECT_TRUE(serializer.load(output));
}

TEST_F(Assets, CapturesSpecularEnvironmentBeforeReplacementAndClear) {
    const TextureUploadData upload{
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(cubeFaceCount * rgba16floatBytesPerPixel),
        .shape = TextureShape::cube,
    };
    auto texture = assets->createTexture(upload);
    auto replacement = assets->createTexture(upload);
    auto flat = assets->createTexture(*makeCheckerboard(4, 2));
    auto sampler = assets->createSampler({});
    ASSERT_TRUE(texture);
    ASSERT_TRUE(replacement);
    ASSERT_TRUE(flat);
    ASSERT_TRUE(sampler);
    Scene scene;
    EXPECT_FALSE(scene.setSpecularEnvironment(*texture, *sampler));
    publish();
    ASSERT_TRUE(scene.setSpecularEnvironment(*texture, *sampler));
    EXPECT_FALSE(scene.setSpecularEnvironment(*flat, *sampler));
    EXPECT_FALSE(scene.setSpecularEnvironment(*texture, {}));
    RenderRequestBuilder builder;
    builder.setScene(scene);
    const auto original = *texture->handle();
    texture = TextureRef{};
    ASSERT_TRUE(scene.setSpecularEnvironment(*replacement, *sampler));
    const auto current = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(current);
    ASSERT_TRUE(current->scene.specularEnvironment);
    EXPECT_EQ(
        current->scene.specularEnvironment->texture, *replacement->handle()
    );
    // A caller can bind the returned selection locally and keep using it
    // after the scene has released its references.
    const auto& selection = scene.specularEnvironment();
    ASSERT_TRUE(scene.clearSpecularEnvironment());
    ASSERT_TRUE(selection);
    EXPECT_EQ(selection->texture, *replacement);
    EXPECT_EQ(selection->sampler, *sampler);

    const auto captured = builder.build();
    ASSERT_TRUE(captured);
    ASSERT_TRUE(captured->scene.specularEnvironment);
    EXPECT_EQ(captured->scene.specularEnvironment->texture, original);
    EXPECT_TRUE(captured->resources.containsAll(
        {.textures = {original}, .samplers = {*sampler->handle()}}
    ));
    const auto cleared = builder.setScene(scene).build();
    ASSERT_TRUE(cleared);
    EXPECT_FALSE(cleared->scene.specularEnvironment);
    EXPECT_TRUE(cleared->resources.textures.empty());
    EXPECT_TRUE(cleared->resources.samplers.empty());
}

TEST_F(Assets, SkyboxCollectionRetainsAssetsAndSnapshotsPublishedHandles) {
    writeSkyShader();
    const TextureUploadData upload{
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(cubeFaceCount * rgba16floatBytesPerPixel),
        .shape = TextureShape::cube,
    };
    auto texture = assets->createTexture(upload);
    auto program = assets->loadShader("shader.bin");
    auto sampler = assets->createSampler({});
    auto triangle = assets->createGeometry(triangleGeometry());
    ASSERT_TRUE(texture);
    ASSERT_TRUE(program);
    ASSERT_TRUE(sampler);
    ASSERT_TRUE(triangle);
    publish();

    Scene scene;
    Skybox sky{
        .texture = *texture,
        .sampler = *sampler,
        .shader = *program,
        .fullscreenTriangle = *triangle,
    };
    ASSERT_TRUE(scene.setSkybox(sky));
    RenderRequestBuilder builder;
    builder.setScene(scene);
    builder.addView({.target = {0}, .camera = CameraMatrices{}});
    ASSERT_TRUE(scene.clearSkybox());
    sky = {};
    program = ShaderRef{};
    sampler = SamplerRef{};
    triangle = GeometryRef{};
    publish();
    const auto cleared = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(cleared);
    EXPECT_TRUE(
        std::holds_alternative<ClearBackground>(cleared->scene.background)
    );

    const auto first = builder.build();
    ASSERT_TRUE(first) << first.error().message();
    const auto original =
        std::get<SkyboxBackground>(first->scene.background).texture;
    const auto accepted = proxy.submit(*first);
    ASSERT_TRUE(accepted) << accepted.error().message();
    ASSERT_TRUE(texture->replace(upload));
    publish();
    EXPECT_EQ(device.recorder.encoder.indexedDraws.size(), 1);
    EXPECT_FALSE(device.textures.contains(original));

    const auto second = builder.build();
    ASSERT_TRUE(second) << second.error().message();
    const auto replacement =
        std::get<SkyboxBackground>(second->scene.background).texture;
    EXPECT_NE(replacement, original);
    ASSERT_TRUE(texture->handle());
    EXPECT_EQ(replacement, *texture->handle());
    EXPECT_EQ(
        std::get<SkyboxBackground>(first->scene.background).texture, original
    );
    EXPECT_FALSE(proxy.submit(*first));
    EXPECT_TRUE(proxy.submit(*second));

    const auto reset = builder.setScene(scene).build();
    ASSERT_TRUE(reset);
    EXPECT_TRUE(
        std::holds_alternative<ClearBackground>(reset->scene.background)
    );
}

TEST_F(Assets, ReloadReadsShaderAgainAndPreservesTheLastGoodVersionOnFailure) {
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    EXPECT_EQ(shader->reload().error().code(), ErrorCode::assetBusy);
    publish();
    const auto original = *shader->handle();
    const auto prior = shader->interface();
    ASSERT_TRUE(prior);
    EXPECT_FALSE(prior->entryPoints.contains(ShaderStage::fragment));
    writeShader('B');
    writeSkyShader();
    ASSERT_TRUE(shader->reload());
    ASSERT_TRUE(shader->interface());
    EXPECT_FALSE(
        shader->interface()->entryPoints.contains(ShaderStage::fragment)
    );
    EXPECT_EQ(*shader->handle(), original);
    publish();
    EXPECT_FALSE(device.shaders.contains(original));
    EXPECT_EQ(device.shaders.at(*shader->handle()).byteCode, Bytes{'B'});
    EXPECT_EQ(shader->version(), 2);
    ASSERT_TRUE(shader->interface());
    EXPECT_TRUE(
        shader->interface()->entryPoints.contains(ShaderStage::fragment)
    );
    EXPECT_EQ(shader->interface()->uniforms.size(), 2u);

    const auto current = *shader->handle();
    writeShader('!');
    ASSERT_TRUE(shader->reload());
    publish();
    EXPECT_EQ(*shader->handle(), current);
    EXPECT_EQ(shader->version(), 2);
    ASSERT_TRUE(shader->interface());
    EXPECT_TRUE(
        shader->interface()->entryPoints.contains(ShaderStage::fragment)
    );
    EXPECT_EQ(shader->error().code(), ErrorCode::deviceOperationFailed);
    std::filesystem::remove(directory / "shader.bin.json");
    const auto r = shader->reload();
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(shader->error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(*shader->handle(), current);
}

TEST_F(Assets, ShaderReloadKeepsPublishedResourceWhenCreationIsRejected) {
    using Queue = kc::ThreadSafeQueue<RendererCommand>;
    auto queue = std::make_shared<Queue>();
    RendererProxy localProxy{RendererCommandSubmitter{queue}};
    AssetStore<ShaderAsset, ShaderRef> store{
        localProxy, &RendererProxy::requestShaderRelease
    };
    auto shader = store.create(kc::Path::join(cfg.paths.assets, "shader.bin"));
    ASSERT_TRUE(shader);
    auto creation = queue->tryPop();
    ASSERT_TRUE(creation);
    const ShaderHandle original{7, 2};
    std::get<RendererCreateShader>(*creation).completion.set_value(original);
    ASSERT_TRUE(store.update());

    queue->close();
    const auto r = shader->reload();
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), ErrorCode::rendererCommandRejected);
    EXPECT_EQ(shader->error().code(), r.error().code());
    EXPECT_EQ(shader->error().message(), r.error().message());
    EXPECT_FALSE(shader->pending());
    EXPECT_EQ(shader->version(), 1);
    EXPECT_EQ(*shader->handle(), original);

    shader = ShaderRef{};
    auto cleanupQueue = std::make_shared<Queue>();
    localProxy = RendererProxy{RendererCommandSubmitter{cleanupQueue}};
    ASSERT_TRUE(store.update());
    const auto release = cleanupQueue->tryPop();
    ASSERT_TRUE(release);
    EXPECT_EQ(std::get<RendererDestroyShader>(*release).handle, original);
}

TEST_F(Assets, MaterialsMustBeRebuiltAfterShaderReplacement) {
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    const auto originalHandle = shader->handle();
    ASSERT_TRUE(originalHandle);
    const auto material = Material::create({.shader = *shader});
    ASSERT_TRUE(material);
    const auto request = RenderRequestBuilder{}
                             .addView({.target = SurfaceHandle{0}})
                             .addDraw({.material = *material})
                             .build();
    ASSERT_TRUE(request);
    ASSERT_TRUE(proxy.submit(*request));
    writeShader('B');
    ASSERT_TRUE(shader->reload());
    publish();
    const auto replacement = shader->handle();
    ASSERT_TRUE(replacement);
    EXPECT_NE(*replacement, *originalHandle);
    EXPECT_EQ((*material)->shader(), *shader);
    EXPECT_FALSE(proxy.submit(*request));
    EXPECT_FALSE(
        RenderRequestBuilder{}.addDraw({.material = *material}).build()
    );
    const auto rebuilt = Material::create({.shader = *shader});
    ASSERT_TRUE(rebuilt);
    const auto rebuiltRequest = RenderRequestBuilder{}
                                    .addView({.target = SurfaceHandle{0}})
                                    .addDraw({.material = *rebuilt})
                                    .build();
    ASSERT_TRUE(rebuiltRequest);
    EXPECT_TRUE(proxy.submit(*rebuiltRequest));
}

TEST_F(Assets, DoesNotCacheUnusedShadersOrDeduplicateProceduralTextures) {
    ShaderHandle original;
    {
        auto shader = assets->loadShader("shader.bin");
        ASSERT_TRUE(shader);
        publish();
        original = *shader->handle();
    }
    publish();
    EXPECT_TRUE(device.shaders.empty());
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    EXPECT_NE(*shader->handle(), original);

    auto left = assets->createTexture(*makeCheckerboard(4, 2));
    auto right = assets->createTexture(*makeCheckerboard(4, 2));
    ASSERT_TRUE(left);
    ASSERT_TRUE(right);
    EXPECT_NE(*left, *right);
    publish();
    EXPECT_NE(*left->handle(), *right->handle());
}

TEST_F(Assets, SamplersShareReferencesAndHaveIndependentLifetimes) {
    auto first = assets->createSampler({});
    auto second = assets->createSampler({});
    auto texture = assets->createTexture(*makeCheckerboard(4, 2));
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    ASSERT_TRUE(texture);
    EXPECT_TRUE(first->pending());
    EXPECT_EQ(first->version(), 0);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_FALSE(first->pending());
    EXPECT_EQ(first->version(), 1);
    ASSERT_TRUE(first->handle());
    ASSERT_TRUE(second->handle());
    const auto original = *first->handle();
    RenderRequest request{
        .resources = {.textures = {*texture->handle()}, .samplers = {original}}
    };
    ASSERT_TRUE(proxy.submit(request));
    EXPECT_NE(original, *second->handle());
    EXPECT_EQ(device.samplers.size(), 2);
    auto retained = *first;
    EXPECT_EQ(retained, *first);
    first = SamplerRef{};
    publish();
    EXPECT_TRUE(device.samplers.contains(original));
    retained = SamplerRef{};
    publish();
    EXPECT_FALSE(device.samplers.contains(original));
    EXPECT_FALSE(proxy.submit(request));
    EXPECT_TRUE(device.samplers.contains(*second->handle()));
    EXPECT_TRUE(device.textures.contains(*texture->handle()));
}

TEST_F(Assets, SamplerCreationErrorsAndPendingCleanupUseTheCommonLifecycle) {
    const auto invalidFilter = static_cast<TextureFilter>(-1);
    auto invalid = assets->createSampler({.filter = invalidFilter});
    ASSERT_TRUE(invalid);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_FALSE(invalid->pending());
    EXPECT_EQ(invalid->handle().error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(invalid->version(), 0);
    invalid = SamplerRef{};
    {
        auto sampler = assets->createSampler({.filter = TextureFilter::linear});
        ASSERT_TRUE(sampler);
        EXPECT_TRUE(sampler->pending());
    }
    ASSERT_TRUE(assets->shutdown());
    EXPECT_TRUE(device.samplers.empty());
    EXPECT_EQ(std::ranges::count(device.events, "destroy sampler"), 1);
    EXPECT_FALSE(assets->createSampler({}));
}

TEST_F(Assets, WaitForPendingPublishesAllAssetsAndReplacementCleanup) {
    auto shader = assets->loadShader("shader.bin");
    auto texture = assets->createTexture(*makeCheckerboard(4, 2));
    ASSERT_TRUE(shader);
    ASSERT_TRUE(texture);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_FALSE(shader->pending());
    EXPECT_FALSE(texture->pending());
    EXPECT_EQ(shader->version(), 1);
    EXPECT_EQ(texture->version(), 1);
    ASSERT_TRUE(shader->handle());
    ASSERT_TRUE(texture->handle());

    const auto original = *texture->handle();
    ASSERT_TRUE(texture->replace(*makeCheckerboard(8, 2)));
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_EQ(texture->version(), 2);
    EXPECT_FALSE(device.textures.contains(original));
    EXPECT_EQ(device.textures.at(*texture->handle()).width, 8);

    texture = TextureRef{};
    shader = ShaderRef{};
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.shaders.empty());
}

TEST_F(Assets, WaitForPendingCompletesFailedOperationsAndKeepsTheirErrors) {
    auto texture = assets->createTexture({});
    ASSERT_TRUE(texture);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_FALSE(texture->pending());
    EXPECT_EQ(texture->handle().error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(texture->error().code(), kc::ErrorCode::invalidArgument);
}

TEST_F(Assets, ShutdownRequiresReferencesReleasedAndDrainsPendingResources) {
    auto texture = assets->createTexture(*makeCheckerboard(4, 2));
    ASSERT_TRUE(texture);
    const auto r = assets->shutdown();
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), ErrorCode::assetInUse);
    auto sampler = assets->createSampler({});
    ASSERT_TRUE(sampler);
    texture = TextureRef{};
    EXPECT_EQ(assets->shutdown().error().code(), ErrorCode::assetInUse);
    sampler = SamplerRef{};
    ASSERT_TRUE(assets->shutdown());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_TRUE(device.samplers.empty());
    EXPECT_FALSE(assets->createTexture(*makeCheckerboard(4, 2)));
    EXPECT_FALSE(assets->loadShader("shader.bin"));
    EXPECT_TRUE(assets->shutdown());
    EXPECT_TRUE(assets->update());
    EXPECT_TRUE(assets->waitForPending());
}

TEST_F(
    Assets, MovingAReferenceTransfersRetentionAndPendingReplacementIsCleanedUp
) {
    auto texture = assets->createTexture(*makeCheckerboard(4, 2));
    ASSERT_TRUE(texture);
    publish();
    auto retained = std::move(*texture);
    EXPECT_FALSE(texture->handle());
    EXPECT_FALSE(texture->replace({}));
    ASSERT_TRUE(retained.replace(*makeCheckerboard(8, 2)));
    retained = TextureRef{};
    ASSERT_TRUE(assets->shutdown());
    EXPECT_TRUE(device.textures.empty());
    EXPECT_EQ(std::ranges::count(device.events, "destroy texture"), 2);
}

TEST_F(Assets, CpuLoadingErrorsDoNotRegisterAnAsset) {
    const auto missing = assets->loadShader("missing.bin");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code(), kc::ErrorCode::fileNotFound);
    std::ofstream(directory / "shader.bin.json") << "{";
    const auto invalid = assets->loadShader("shader.bin");
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::jsonParsingError);
    writeShader('A');
    auto shader = assets->loadShader("shader.bin");
    ASSERT_TRUE(shader);
    publish();
    EXPECT_TRUE(shader->handle());
}

TEST(AssetReference, EmptyReferencesCannotAccessResources) {
    ShaderRef shader;
    TextureRef texture;
    SamplerRef sampler;
    GeometryRef geometry;
    EXPECT_FALSE(geometry.handle());
    EXPECT_FALSE(geometry.bounds());
    EXPECT_FALSE(geometry.pending());
    EXPECT_FALSE(sampler.handle());
    EXPECT_FALSE(shader.handle());
    EXPECT_FALSE(shader.reload());
    EXPECT_FALSE(texture.handle());
    EXPECT_FALSE(texture.replace({}));
    EXPECT_FALSE(shader.pending());
    EXPECT_EQ(shader.version(), 0);
    EXPECT_TRUE(shader.error().valid());
}

TEST(GeometryUpload, RejectedCreationDoesNotLeaveAnAssetRegistered) {
    using Queue = kc::ThreadSafeQueue<RendererCommand>;
    auto queue = std::make_shared<Queue>();
    RendererProxy proxy{RendererCommandSubmitter{queue}};
    AssetStore<GeometryAsset, GeometryRef> store{
        proxy, &RendererProxy::requestPrimitiveRelease
    };
    queue->close();
    const auto geometry = store.create(triangleGeometry());
    ASSERT_FALSE(geometry);
    EXPECT_EQ(geometry.error().code(), ErrorCode::rendererCommandRejected);
    EXPECT_FALSE(store.hasReferences());
    EXPECT_TRUE(store.update());
}

struct TestAssetRecord : AssetRecord<TextureHandle> {
    using AssetRecord::adoptCreationFuture;
};

TEST(AssetCreation, BrokenPromiseBecomesAnError) {
    TestAssetRecord record;
    {
        std::promise<Result<TextureHandle>> promise;
        record.adoptCreationFuture(promise.get_future());
    }
    record.poll();
    EXPECT_FALSE(record.pending());
    EXPECT_EQ(record.error().code(), ErrorCode::invalidFuture);
    EXPECT_FALSE(record.handle());
    EXPECT_TRUE(record.empty());
}

TEST(AssetRetirement, RejectedReleaseKeepsItsHandleAndOtherRecordsProgress) {
    using Queue = kc::ThreadSafeQueue<RendererCommand>;
    auto queue = std::make_shared<Queue>();
    RendererProxy proxy{RendererCommandSubmitter{queue}};
    AssetStore<TextureAsset, TextureRef> store{
        proxy, &RendererProxy::requestTextureRelease
    };
    const auto image = makeCheckerboard(4, 2);
    ASSERT_TRUE(image);

    auto first = store.create(*image);
    ASSERT_TRUE(first);
    auto firstRecord = decltype(store)::weakReference(*first).lock();
    auto creation = queue->tryPop();
    ASSERT_TRUE(creation);
    std::get<RendererCreateTexture>(*creation).completion.set_value(
        TextureHandle{7, 2}
    );
    ASSERT_TRUE(store.update());
    ASSERT_EQ(*first->handle(), (TextureHandle{7, 2}));

    ASSERT_TRUE(first->replace(*image));
    creation = queue->tryPop();
    ASSERT_TRUE(creation);
    std::get<RendererCreateTexture>(*creation).completion.set_value(
        TextureHandle{9, 1}
    );
    auto second = store.create(*image);
    ASSERT_TRUE(second);
    auto secondRecord = decltype(store)::weakReference(*second).lock();
    creation = queue->tryPop();
    ASSERT_TRUE(creation);
    std::get<RendererCreateTexture>(*creation).completion.set_value(
        TextureHandle{8, 1}
    );
    EXPECT_TRUE(second->pending());

    queue->close();
    const auto r = store.update();
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), ErrorCode::rendererCommandRejected);
    ASSERT_TRUE(firstRecord->nextRetiredHandle());
    EXPECT_EQ(*firstRecord->nextRetiredHandle(), (TextureHandle{7, 2}));
    EXPECT_EQ(*first->handle(), (TextureHandle{9, 1}));
    EXPECT_FALSE(second->pending());
    EXPECT_EQ(second->version(), 1);
    ASSERT_TRUE(second->handle());
    EXPECT_EQ(*second->handle(), (TextureHandle{8, 1}));

    auto retryQueue = std::make_shared<Queue>();
    proxy = RendererProxy{RendererCommandSubmitter{retryQueue}};
    ASSERT_TRUE(store.update());
    EXPECT_FALSE(firstRecord->nextRetiredHandle());
    const auto release = retryQueue->tryPop();
    ASSERT_TRUE(release);
    EXPECT_EQ(
        std::get<RendererDestroyTexture>(*release).handle, (TextureHandle{7, 2})
    );
    first = TextureRef{};
    second = TextureRef{};
    firstRecord.reset();
    secondRecord.reset();
    EXPECT_TRUE(store.update());
}

TEST(
    ShaderLifetime,
    RetiresMatchingPipelinesAfterAcceptedFramesAndRejectsStaleDraws
) {
    TestDevice device;
    ShaderDescription description{.vertexInputs = ShaderVertexInputs{}};
    const auto shader = device.createShader(description);
    const auto other = device.createShader(description);
    ASSERT_TRUE(shader);
    ASSERT_TRUE(other);
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(triangleGeometry());
    ASSERT_TRUE(primitive);
    RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = *shader},
                  {.primitives = {{.primitive = *primitive}},
                   .shader = *other}}},
        .views = {{.target = SurfaceHandle{0}}},
    };
    ASSERT_TRUE(renderer.submit(request));
    device.busy = true;
    renderer.processPendingFrame();
    renderer.destroyShader(*shader);
    EXPECT_EQ(
        device.events,
        (std::vector<Str>{
            "busy", "create pipeline", "create pipeline", "submit", "idle",
            "destroy pipeline 1", "destroy shader"
        })
    );
    EXPECT_FALSE(renderer.submit(request));
    request.scene.drawGroups.erase(request.scene.drawGroups.begin());
    ASSERT_TRUE(renderer.submit(request));
    renderer.processPendingFrame();
    EXPECT_EQ(device.pipelineCount, 2);
    renderer.destroyShader(*other);
    EXPECT_EQ(device.events[device.events.size() - 2], "destroy pipeline 2");
    renderer.destroyPrimitive(*primitive);
}

}  // namespace
