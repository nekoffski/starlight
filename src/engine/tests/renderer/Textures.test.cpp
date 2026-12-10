#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <glm/ext/matrix_clip_space.hpp>
#include <initializer_list>
#include <kcore/Functional.hh>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "PassSequence.hh"
#include "starlight/asset/Texture.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/RendererProxy.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/executor/RenderExecutor.hh"
#include "starlight/renderer/executor/RendererCommandDispatcher.hh"
#include "starlight/renderer/frontend/ForwardRenderPath.hh"
#include "starlight/renderer/frontend/FrameTextureParameters.hh"
#include "starlight/renderer/frontend/Renderer.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"
#include "starlight/renderer/postprocess/Bloom.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace {

TEST(Checkerboard, AlternatesCellsWithOpaqueRgbaPixels) {
    auto image = sl::makeCheckerboard(4, 2);
    ASSERT_TRUE(image);
    EXPECT_EQ(image->pixels.size(), 64);
    EXPECT_EQ(image->pixels[0], sl::Byte(240));
    EXPECT_EQ(image->pixels[8], sl::Byte(32));
    EXPECT_EQ(image->pixels[32], sl::Byte(32));
    EXPECT_EQ(image->pixels[40], sl::Byte(240));
    for (size_t i = 3; i < image->pixels.size(); i += 4) {
        EXPECT_EQ(image->pixels[i], sl::Byte(255));
    }
    EXPECT_FALSE(sl::makeCheckerboard(0, 2));
    EXPECT_FALSE(sl::makeCheckerboard(4, 0));
    EXPECT_FALSE(sl::makeCheckerboard(16385, 1));
}

TEST(ShaderResourceDependencies, MergesInPlaceAndHandlesSelfMerge) {
    sl::ShaderResourceDependencies resources{
        .textures = {{3, 1}, {3, 1}}, .samplers = {{4, 1}, {4, 1}}
    };
    const sl::ShaderResourceDependencies source{
        .textures = {{3, 1}, {3, 2}}, .samplers = {{4, 1}, {4, 2}}
    };
    resources.mergeWith(source);
    resources.mergeWith(resources);
    EXPECT_EQ(
        resources.textures, (std::vector<sl::TextureHandle>{{3, 1}, {3, 2}})
    );
    EXPECT_EQ(
        resources.samplers, (std::vector<sl::SamplerHandle>{{4, 1}, {4, 2}})
    );
    EXPECT_EQ(
        source.textures, (std::vector<sl::TextureHandle>{{3, 1}, {3, 2}})
    );
    EXPECT_EQ(
        source.samplers, (std::vector<sl::SamplerHandle>{{4, 1}, {4, 2}})
    );
}

TEST(ShaderParameters, OwnsColumnMajorMatrixCopy) {
    auto matrix =
        glm::translate(sl::Mat4f{1.0f}, sl::Vec3f{0.25f, -0.5f, 0.75f});
    const auto block = sl::ShaderParameterBlock::fromValue("transform", matrix);
    matrix = sl::Mat4f{0.0f};

    std::array<sl::f32, 16> values;
    ASSERT_EQ(block.bytes.size(), sizeof(values));
    std::memcpy(values.data(), block.bytes.data(), sizeof(values));
    EXPECT_EQ(block.name, "transform");
    EXPECT_FLOAT_EQ(values[0], 1.0f);
    EXPECT_FLOAT_EQ(values[12], 0.25f);
    EXPECT_FLOAT_EQ(values[13], -0.5f);
    EXPECT_FLOAT_EQ(values[14], 0.75f);
    EXPECT_FLOAT_EQ(values[15], 1.0f);
}

// Keep one frame pending so destruction must handle both CPU and GPU lifetime.
class BusyDevice : public sl::RenderDevice {
   public:
    bool alive{true};
    bool busy{true};
    std::vector<std::string> events;
    sl::ShaderHandle shader{7, 2};
    sl::ShaderDescription shaderDescription;
    sl::ShaderResourceKind textureKind{sl::ShaderResourceKind::colorTexture};
    std::unordered_set<sl::SurfaceHandle> surfaces{{0}, {1}};
    sl::u32 nextSurfaceId{2};
    sl::u32 nextBufferId{0};

    sl::Result<void> trySubmitFrame(RecordFrame) override {
        EXPECT_TRUE(alive);
        if (std::exchange(busy, false)) {
            events.push_back("busy");
            return sl::Error::unexpected(
                sl::ErrorCode::tooManyFramesInFlight, "busy"
            );
        }
        events.push_back("submit");
        return {};
    }
    void waitIdle() override { events.push_back("idle"); }
    void destroyTexture(sl::TextureHandle) override {
        events.push_back("destroy");
        alive = false;
    }
    sl::Result<sl::ShaderResourceKind> sampledTextureKind(
        sl::TextureHandle
    ) const override {
        return textureKind;
    }
    sl::Result<void> validateResources(
        const sl::ShaderResourceDependencies&
    ) const override {
        if (not alive) {
            return sl::Error::unexpected(
                kc::ErrorCode::invalidArgument, "released"
            );
        }
        return {};
    }
    sl::Result<sl::SurfaceHandle> attachSurface(
        std::shared_ptr<sl::RenderSurfaceProvider>
    ) override {
        const sl::SurfaceHandle handle{nextSurfaceId++};
        surfaces.insert(handle);
        return handle;
    }
    bool hasSurface(sl::SurfaceHandle handle) const override {
        return surfaces.contains(handle);
    }
    void destroySurface(sl::SurfaceHandle handle) override {
        surfaces.erase(handle);
        events.push_back("destroy surface");
    }
    sl::Result<sl::ShaderHandle> createShader(
        const sl::ShaderDescription&
    ) override {
        return sl::ShaderHandle{};
    }
    void destroyShader(sl::ShaderHandle) override {}
    const sl::ShaderDescription* getShaderDescription(
        sl::ShaderHandle handle
    ) const override {
        return handle == shader ? &shaderDescription : nullptr;
    }
    sl::Result<sl::GraphicsPipelineHandle> createGraphicsPipeline(
        const sl::GraphicsPipelineDescription&
    ) override {
        return sl::GraphicsPipelineHandle{};
    }
    void destroyGraphicsPipeline(sl::GraphicsPipelineHandle) override {}
    sl::Result<sl::DeviceBufferHandle> createBuffer(
        const sl::DeviceBufferDescription&
    ) override {
        return sl::DeviceBufferHandle{nextBufferId++};
    }
    void destroyBuffer(sl::DeviceBufferHandle) override {}
    sl::Result<sl::TextureHandle> createDepthTexture(
        const sl::DepthTextureDescription&
    ) override {
        return sl::TextureHandle{0};
    }
    sl::Result<sl::TextureHandle> createTexture(
        const sl::TextureUploadData&
    ) override {
        return sl::TextureHandle{0};
    }
    sl::Result<sl::SamplerHandle> createSampler(
        const sl::SamplerDescription&
    ) override {
        return sl::SamplerHandle{0};
    }
    void destroySampler(sl::SamplerHandle) override {
        events.push_back("destroy sampler");
    }
};

class CapturedFrame : public sl::RenderPassRecorder,
                      public sl::RenderPassEncoder {
   public:
    std::vector<std::vector<sl::ShaderParameterBlock>> bindings;
    std::vector<sl::ShaderResourceDependencies> sampledResources;
    std::vector<sl::RenderTarget> targets;
    std::vector<sl::ColorTextureDescription> colorAcquisitions;
    std::vector<sl::DepthTextureDescription> depthAcquisitions;
    std::vector<sl::DepthAttachment> depthAttachments;
    sl::TextureHandle frameColorTexture{27, 4};
    sl::TextureHandle frameDepthTexture{19, 3};
    sl::Opt<sl::RenderTarget> unavailableTarget;
    sl::Opt<sl::Vec2u> drawableSize;
    std::vector<sl::SurfaceHandle> drawableAcquisitions;
    sl::Error parameterError;
    bool pipelineBound{false};
    size_t indexedDraws{0};

    sl::Result<sl::Vec2u> acquireDrawableSize(
        sl::SurfaceHandle surface
    ) override {
        drawableAcquisitions.push_back(surface);
        if (drawableSize) {
            return *drawableSize;
        }
        return sl::Error::unexpected(
            sl::ErrorCode::renderSurfaceNotDrawable, "No drawable"
        );
    }

    sl::Result<sl::TextureHandle> acquireSampledDepthTexture(
        const sl::DepthTextureDescription& description
    ) override {
        const auto id =
            frameDepthTexture.id + sl::u32(depthAcquisitions.size());
        depthAcquisitions.push_back(description);
        return sl::TextureHandle{id, frameDepthTexture.generation};
    }

    sl::Result<sl::TextureHandle> acquireSampledColorTexture(
        const sl::ColorTextureDescription& description
    ) override {
        const auto id =
            frameColorTexture.id + sl::u32(colorAcquisitions.size());
        colorAcquisitions.push_back(description);
        return sl::TextureHandle{id, frameColorTexture.generation};
    }

    sl::Result<void> renderPass(
        const sl::RenderPassDescription& description,
        const sl::RenderPassCallback& record
    ) override {
        pipelineBound = false;
        if (not description.colorAttachments.empty()) {
            targets.push_back(description.colorAttachments.front().target);
            if (unavailableTarget && targets.back() == *unavailableTarget) {
                return sl::Error::unexpected(
                    sl::ErrorCode::renderSurfaceNotDrawable,
                    "Target is unavailable"
                );
            }
        }
        if (description.depthAttachment) {
            depthAttachments.push_back(*description.depthAttachment);
        }
        return record(*this);
    }
    sl::Result<sl::AttachmentFormats> attachmentFormats() const override {
        return sl::AttachmentFormats{
            .color = sl::TextureFormat::bgra8unorm,
            .depth = sl::DepthFormat::depth32float,
        };
    }
    sl::Result<void> setPipeline(sl::GraphicsPipelineHandle) override {
        pipelineBound = true;
        return {};
    }
    sl::Result<void> setVertexBuffer(const sl::DeviceBufferSlice&) override {
        return {};
    }
    sl::Result<void> setIndexBuffer(const sl::DeviceBufferSlice&) override {
        return {};
    }
    sl::Result<void> setShaderParameters(
        std::span<const sl::ShaderParameterBlock> parameters,
        const sl::ShaderResourceDependencies& resources
    ) override {
        EXPECT_TRUE(pipelineBound);
        bindings.emplace_back(parameters.begin(), parameters.end());
        sampledResources.push_back(resources);
        if (parameterError.valid()) {
            return sl::Error::unexpected(parameterError);
        }
        return {};
    }
    sl::Result<void> draw(sl::u32) override { return {}; }
    sl::Result<void> drawIndexed(const sl::IndexedDrawDescription&) override {
        ++indexedDraws;
        return {};
    }
};

class RecordingDevice : public BusyDevice {
   public:
    explicit RecordingDevice() {
        shaderDescription.vertexInputs = sl::ShaderVertexInputs{};
    }

    CapturedFrame frame;
    sl::Error recordingError;
    size_t busyAttempts{0};

    sl::Result<void> trySubmitFrame(RecordFrame record) override {
        EXPECT_TRUE(alive);
        if (busyAttempts > 0) {
            --busyAttempts;
            events.push_back("busy");
            return sl::Error::unexpected(
                sl::ErrorCode::tooManyFramesInFlight, "busy"
            );
        }

        recordingError.reset();
        const auto r = record(frame);
        if (r) {
            events.push_back("submit");
        } else {
            recordingError = r.error();
        }
        return r;
    }
};

TEST(RendererValidation, RejectsInvalidParameterBlocksBeforeAcceptance) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "surface"}};
    sl::Renderer renderer{{}, device};
    const auto surface =
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{3});
    const auto rejects = [&](std::vector<sl::ShaderParameterBlock> blocks,
                             std::string_view message) {
        SCOPED_TRACE(message);
        const auto r = renderer.submit({
            .scene =
                {.items =
                     {{.shader = device.shader,
                       .parameters = std::move(blocks)}}},
            .views = {{.target = sl::SurfaceHandle{0}}},
        });
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_NE(r.error().message().find(message), std::string::npos);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.bindings.empty());
        EXPECT_TRUE(device.frame.targets.empty());
    };
    rejects({}, "Missing shader parameter block: surface");
    rejects(
        {sl::ShaderParameterBlock::fromValue("unknown", sl::u32{3})},
        "Unknown shader parameter block: unknown"
    );
    rejects(
        {sl::ShaderParameterBlock::fromValue("surface", sl::u64{3})},
        "size mismatch for surface"
    );
    rejects({surface, surface}, "Duplicate shader parameter block: surface");

    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    ASSERT_TRUE(renderer.submit({
        .scene =
            {.items =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader,
                   .parameters = {surface}}}},
        .views = {{.target = sl::SurfaceHandle{0}}},
    }));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 1);
    EXPECT_EQ(device.frame.bindings.front().front().bytes, surface.bytes);
}

TEST(RendererValidation, RequiresCompleteParametersForEveryItemAndView) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(sl::u32), "surface"}, {1, sizeof(sl::u32), "view"}
    };
    sl::Renderer renderer{{}, device};
    const auto surface =
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{3});
    const auto view = sl::ShaderParameterBlock::fromValue("view", sl::u32{1});
    const auto unused =
        sl::ShaderParameterBlock::fromValue("unused", sl::u32{1});
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderRequest valid{
        .scene =
            {.items =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader,
                   .parameters = {surface}}}},
        .views = {
            {.target = sl::SurfaceHandle{0}, .parameters = {view}},
            {.target = sl::SurfaceHandle{1}, .parameters = {view}},
        },
    };
    const auto rejectsView = [&](std::vector<sl::ShaderParameterBlock> blocks) {
        auto request = valid;
        request.views.back().parameters = std::move(blocks);
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.targets.empty());
    };
    rejectsView({});
    rejectsView({sl::ShaderParameterBlock::fromValue("view", sl::u64{1})});
    rejectsView({sl::ShaderParameterBlock::fromValue("unknown", sl::u32{1})});
    rejectsView({view, view});
    rejectsView({view, unused, unused});
    rejectsView({view, surface});

    auto request = valid;
    request.scene.items.push_back(
        {.primitives = {{.primitive = *primitive}}, .shader = device.shader}
    );
    EXPECT_FALSE(renderer.submit(request));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_TRUE(device.frame.bindings.empty());
    request.scene.items.back().parameters = {
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{9})
    };
    request.views.back().parameters.push_back(unused);
    ASSERT_TRUE(renderer.submit(request));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 4);
    EXPECT_EQ(device.frame.bindings[0][0].bytes, surface.bytes);
    EXPECT_EQ(
        device.frame.bindings[1][0].bytes,
        request.scene.items.back().parameters.front().bytes
    );
}

TEST(RendererValidation, ValidatesItemParametersWithoutViews) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "surface"}};
    sl::Renderer renderer{{}, device};
    sl::RenderRequest request{.scene = {.items = {{.shader = device.shader}}}};
    EXPECT_FALSE(renderer.submit(request));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    request.scene.items.front().parameters = {
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{3})
    };
    EXPECT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_TRUE(device.frame.bindings.empty());
}

TEST(RendererValidation, ChecksSamplerSlotsWithOrWithoutTextureRequirements) {
    using namespace sl;
    RecordingDevice device;
    device.shaderDescription.resourceTables = {{
        .name = "resources",
        .size = 16,
        .arrays = {
            {ShaderResourceKind::colorTexture, 1, 0, 8, 0},
            {ShaderResourceKind::sampler, 1, 8, 8, 0}
        },
    }};
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    constexpr TextureHandle texture{0, 1};
    constexpr SamplerHandle validSampler{0, 1};

    for (const bool requireTextureKind : {false, true}) {
        SCOPED_TRACE(requireTextureKind);
        RenderRequest request{
            .views = {{.target = SurfaceHandle{0}}},
            .resources = {.textures = {texture}, .samplers = {{1, 1}}},
        };
        auto& item = request.scene.items.emplace_back();
        item.primitives = {{.primitive = *primitive}};
        item.shader = device.shader;
        item.sampledResources = request.resources;
        if (requireTextureKind) {
            item.textureRequirements = {
                {texture, ShaderResourceKind::colorTexture}
            };
        }

        const auto invalid = renderer.submit(request);
        ASSERT_FALSE(invalid);
        EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            invalid.error().message(),
            "Sampled resource index exceeds shader array capacity"
        );
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );

        request.resources.samplers = {validSampler};
        item.sampledResources.samplers = {validSampler};
        const auto recordedDraws = device.frame.sampledResources.size();
        ASSERT_TRUE(renderer.submit(request));
        ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
        ASSERT_EQ(device.frame.sampledResources.size(), recordedDraws + 1);
        EXPECT_EQ(
            device.frame.sampledResources.back().samplers,
            (std::vector{validSampler})
        );
    }
}

TEST(RenderViews, RecordsIndependentViewSnapshotsForTheSameScene) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(sl::Mat4f), "view"}, {1, sizeof(sl::Mat4f), "transform"}
    };
    sl::Renderer renderer{{}, device};
    const auto model =
        sl::ShaderParameterBlock::fromValue("transform", sl::Mat4f{1.0f});
    const auto first =
        sl::ShaderParameterBlock::fromValue("view", sl::Mat4f{1.0f});
    const auto second = sl::ShaderParameterBlock::fromValue(
        "view", glm::translate(sl::Mat4f{1.0f}, sl::Vec3f{2, 0, 0})
    );
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    sl::RenderRequest request{
        .scene =
            {.items =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader,
                   .parameters = {model}}}},
        .views = {
            {.target = sl::SurfaceHandle{0}, .parameters = {first}},
            {.target = sl::SurfaceHandle{1}, .parameters = {second}}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    request.views.front().parameters.front().bytes.clear();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 2);
    ASSERT_EQ(device.frame.bindings[0].size(), 2);
    ASSERT_EQ(device.frame.bindings[1].size(), 2);
    EXPECT_EQ(device.frame.bindings[0][0].bytes, model.bytes);
    EXPECT_EQ(device.frame.bindings[1][0].bytes, model.bytes);
    EXPECT_EQ(device.frame.bindings[0][1].bytes, first.bytes);
    EXPECT_EQ(device.frame.bindings[1][1].bytes, second.bytes);
    EXPECT_EQ(
        device.frame.targets, (std::vector<sl::RenderTarget>{
                                  sl::SurfaceHandle{0}, sl::SurfaceHandle{1}
                              })
    );
}

constexpr auto forwardLightingBlock = "forwardLighting";

TEST(ForwardRenderPath, BindsSharedLightingAndPreservesCustomLightBlocks) {
    using namespace sl;
    class MixedShadersDevice : public RecordingDevice {
       public:
        const ShaderHandle customShader{8, 2};
        const ShaderDescription customDescription{
            .vertexInputs = ShaderVertexInputs{},
            .uniforms = {
                {0, sizeof(CameraMatrices), "view"}, {1, sizeof(Vec4f), "light"}
            },
        };

        const ShaderDescription* getShaderDescription(
            ShaderHandle handle
        ) const override {
            return handle == customShader
                       ? &customDescription
                       : RecordingDevice::getShaderDescription(handle);
        }
    } device;
    device.shaderDescription.uniforms = {
        {0, sizeof(CameraMatrices), "view"},
        {1, sizeof(Vec4f), forwardLightingBlock},
        {2, 32, "forwardPointLight"},
    };
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const CameraMatrices first;
    const CameraMatrices second{
        .worldToView = glm::translate(Mat4f{1.0f}, Vec3f{2, 0, 0})
    };
    const auto customLight =
        ShaderParameterBlock::fromValue("light", Vec4f{1, 2, 3, 4});
    const auto stockLight = ShaderParameterBlock::fromValue(
        forwardLightingBlock, Vec4f{0, 1, 0, 0.75f}
    );
    const auto light = std::make_shared<const DirectionalLight>(
        DirectionalLight{.directionTo = {0, 2, 0}, .intensity = 0.75f}
    );
    const PointLight pointLight{
        .position = {1, 2, 3},
        .color = {0.25f, 0.5f, 0.75f},
        .intensity = 2.0f,
        .range = 4.0f,
    };
    const auto pointBlock = ShaderParameterBlock::fromValue(
        "forwardPointLight",
        std::array{Vec4f{1, 2, 3, 4}, Vec4f{0.25f, 0.5f, 0.75f, 2.0f}}
    );
    RenderRequest request{
        .scene =
            {.items =
                 {
                     {.primitives = {{.primitive = *primitive}},
                      .shader = device.shader},
                     {.primitives = {{.primitive = *primitive}},
                      .shader = device.customShader,
                      .parameters = {customLight}},
                 },
             .directionalLights = {light},
             .pointLights = {pointLight}},
        .views = {
            {.target = SurfaceHandle{0}, .camera = first},
            {.target = SurfaceHandle{1}, .camera = second}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    request.views.clear();
    request.scene.directionalLights.clear();
    request.scene.pointLights.clear();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);

    const auto& bindings = device.frame.bindings;
    ASSERT_EQ(bindings.size(), 4);
    EXPECT_EQ(device.frame.indexedDraws, 4);
    const auto firstView = ShaderParameterBlock::fromValue("view", first);
    const auto secondView = ShaderParameterBlock::fromValue("view", second);
    for (u64 viewIndex = 0; viewIndex < 2; ++viewIndex) {
        const auto& view = viewIndex == 0 ? firstView : secondView;
        const auto& stockBlocks = bindings[2 * viewIndex];
        const auto& customBlocks = bindings[2 * viewIndex + 1];
        ASSERT_EQ(stockBlocks.size(), 3);
        ASSERT_EQ(customBlocks.size(), 2);
        EXPECT_EQ(stockBlocks[0].bytes, view.bytes);
        EXPECT_EQ(stockBlocks[1].name, stockLight.name);
        EXPECT_EQ(stockBlocks[1].bytes, stockLight.bytes);
        EXPECT_EQ(stockBlocks[2].name, pointBlock.name);
        EXPECT_EQ(stockBlocks[2].bytes, pointBlock.bytes);
        EXPECT_EQ(customBlocks[0].name, customLight.name);
        EXPECT_EQ(customBlocks[0].bytes, customLight.bytes);
        EXPECT_EQ(customBlocks[1].bytes, view.bytes);
    }
}

TEST(ForwardRenderPath, RejectsInvalidTypedInputsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(CameraMatrices), "view"},
        {1, sizeof(Vec4f), forwardLightingBlock}
    };
    Renderer renderer{{}, device};
    RenderRequest request{
        .scene = {.items = {{.shader = device.shader}}},
        .views = {{.target = SurfaceHandle{0}, .camera = CameraMatrices{}}},
    };
    const auto expectRejected = [&](std::string_view message) {
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    request.scene.directionalLights = {nullptr};
    expectRejected("Missing directional light reference");

    const auto infinity = std::numeric_limits<f32>::infinity();
    for (const auto& light : std::array{
             DirectionalLight{.directionTo = {0, 0, 0}},
             DirectionalLight{.directionTo = {infinity, 0, 0}},
             DirectionalLight{.intensity = -1.0f},
             DirectionalLight{.intensity = infinity},
         }) {
        request.scene.directionalLights = {
            std::make_shared<const DirectionalLight>(light)
        };
        expectRejected("Invalid directional light");
    }

    const auto light = std::make_shared<const DirectionalLight>();
    request.scene.directionalLights = {light, light};
    expectRejected("The forward path supports one directional light");

    request.scene.directionalLights = {light};
    request.views.front().camera->worldToView[0][0] = infinity;
    expectRejected("Invalid camera matrices");
    request.views.front().camera = CameraMatrices{};

    auto& parameters = request.scene.items.front().parameters;
    parameters.push_back(
        ShaderParameterBlock::fromValue(forwardLightingBlock, Vec4f{1.0f})
    );
    expectRejected("Duplicate shader parameter block: forwardLighting");

    parameters.clear();
    EXPECT_TRUE(renderer.submit(request));
}

TEST(ForwardRenderPath, RejectsInvalidPointLightsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    RenderRequest request;
    request.views.push_back({.target = SurfaceHandle{0}});
    const auto infinity = std::numeric_limits<f32>::infinity();
    const auto nan = std::numeric_limits<f32>::quiet_NaN();
    for (const auto& light : std::array{
             PointLight{.position = {0, infinity, 0}},
             PointLight{.color = {-0.1f, 0, 0}},
             PointLight{.color = {0, nan, 0}},
             PointLight{.color = {0, 0, 1.1f}},
             PointLight{.intensity = -1.0f},
             PointLight{.intensity = infinity},
             PointLight{.range = 0.0f},
             PointLight{.range = -1.0f},
             PointLight{.range = infinity},
         }) {
        request.scene.pointLights = {light};
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(r.error().message(), "Invalid point light");
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    }

    request.scene.pointLights = {PointLight{}, PointLight{}};
    const auto r = renderer.submit(request);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "The forward path supports one point light");
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

TEST(RenderViews, SkipsUnavailableTargetAndRecordsTheNextView) {
    RecordingDevice device;
    device.frame.unavailableTarget = sl::SurfaceHandle{0};
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "view"}};
    sl::Renderer renderer{{}, device};
    const auto first = sl::ShaderParameterBlock::fromValue("view", sl::u32{1});
    const auto second = sl::ShaderParameterBlock::fromValue("view", sl::u32{2});
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderRequest request{
        .scene =
            {.items =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader}}},
        .views = {
            {.target = sl::SurfaceHandle{0}, .parameters = {first}},
            {.target = sl::SurfaceHandle{1}, .parameters = {second}}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_EQ(
        device.frame.targets, (std::vector<sl::RenderTarget>{
                                  sl::SurfaceHandle{0}, sl::SurfaceHandle{1}
                              })
    );
    ASSERT_EQ(device.frame.bindings.size(), 1);
    ASSERT_EQ(device.frame.bindings.front().size(), 1);
    EXPECT_EQ(device.frame.bindings.front().front().bytes, second.bytes);
}

TEST(RendererResources, BindsOnlyEachItemsSampledResources) {
    RecordingDevice device;
    sl::Renderer renderer{{}, device};
    const sl::ShaderResourceDependencies first{
        .textures = {{0}}, .samplers = {{0}}
    };
    const sl::ShaderResourceDependencies second{
        .textures = {{7}}, .samplers = {{5}}
    };
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderItem item{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    sl::RenderRequest request{
        .scene = {.items = {item, item, item}},
        .views = {{.target = sl::SurfaceHandle{0}}},
        .resources = first,
    };
    request.scene.items[0].sampledResources = first;
    request.scene.items[1].sampledResources = second;
    const auto missingResources = renderer.submit(request);
    ASSERT_FALSE(missingResources);
    EXPECT_EQ(missingResources.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    request.resources.textures.push_back(second.textures.front());
    EXPECT_FALSE(renderer.submit(request));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    request.resources.mergeWith(second);
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    const auto& sampled = device.frame.sampledResources;
    ASSERT_EQ(sampled.size(), 3);
    EXPECT_EQ(sampled[0].textures, first.textures);
    EXPECT_EQ(sampled[0].samplers, first.samplers);
    EXPECT_EQ(sampled[1].textures, second.textures);
    EXPECT_EQ(sampled[1].samplers, second.samplers);
    EXPECT_TRUE(sampled[2].textures.empty());
    EXPECT_TRUE(sampled[2].samplers.empty());
}

TEST(RenderViews, RejectsInvalidAndUnknownSurfacesBeforeQueueing) {
    RecordingDevice device;
    sl::Renderer renderer{{}, device};
    for (const auto invalid :
         {sl::SurfaceHandle{}, sl::SurfaceHandle{9}, sl::SurfaceHandle{0, 1}}) {
        const auto r = renderer.submit(
            {.views = {{.target = sl::SurfaceHandle{0}}, {.target = invalid}}}
        );
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.targets.empty());
    }
}

TEST(RenderViews, RetriesOwnedFramesInOrderBeforeRetiringAResource) {
    class ObservedPath final : public sl::RenderPath {
       public:
        const sl::RenderItem* submittedItems{nullptr};
        mutable size_t preparations{0};

        sl::Result<sl::FramePlan> prepare(
            sl::RenderRequest request, const ShaderLookup& lookupShader
        ) const override {
            ++preparations;
            EXPECT_EQ(request.scene.items.data(), submittedItems);
            return m_forward.prepare(std::move(request), lookupShader);
        }

       private:
        sl::ForwardRenderPath m_forward;
    };

    RecordingDevice device;
    device.busyAttempts = 2;
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "view"}};
    sl::Config config;
    config.renderer.maxFramesInFlight = 2;
    sl::Renderer renderer{config, device};
    sl::RendererCommandDispatcher dispatcher{renderer};
    const auto path = std::make_shared<ObservedPath>();
    const auto submit = [&](const sl::RenderRequest& request) {
        sl::RendererSubmit command{.request = request, .path = path};
        path->submittedItems = command.request.scene.items.data();
        auto reply = command.completion.get_future();
        dispatcher.dispatch(std::move(command));
        return reply.get();
    };
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);

    const sl::ShaderResourceDependencies resources{
        .textures = {sl::TextureHandle{0}}
    };
    const auto first = sl::ShaderParameterBlock::fromValue("view", sl::u32{1});
    const auto second = sl::ShaderParameterBlock::fromValue("view", sl::u32{2});
    sl::RenderRequest request{
        .scene =
            {.items =
                 {
                     {.primitives = {{.primitive = *primitive}},
                      .shader = device.shader,
                      .sampledResources = resources},
                 }},
        .views = {{.target = sl::SurfaceHandle{0}, .parameters = {first}}},
        .resources = resources,
    };
    ASSERT_TRUE(submit(request));
    request.views.front() = {
        .target = sl::SurfaceHandle{1}, .parameters = {second}
    };
    ASSERT_TRUE(submit(request));
    const auto full = submit(request);
    ASSERT_FALSE(full);
    EXPECT_EQ(full.error().code(), sl::ErrorCode::tooManyFrameRequests);
    request = {};
    EXPECT_EQ(path->preparations, 2);

    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.targets.empty());
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.targets.size(), 1);
    EXPECT_EQ(
        device.frame.targets.front(), sl::RenderTarget{sl::SurfaceHandle{0}}
    );
    EXPECT_EQ(device.frame.indexedDraws, 1);

    renderer.destroyTexture(resources.textures.front());
    ASSERT_EQ(device.frame.targets.size(), 2);
    EXPECT_EQ(
        device.frame.targets.back(), sl::RenderTarget{sl::SurfaceHandle{1}}
    );
    ASSERT_EQ(device.frame.bindings.size(), 2);
    ASSERT_EQ(device.frame.bindings[0].size(), 1);
    ASSERT_EQ(device.frame.bindings[1].size(), 1);
    EXPECT_EQ(device.frame.bindings[0].front().bytes, first.bytes);
    EXPECT_EQ(device.frame.bindings[1].front().bytes, second.bytes);
    ASSERT_EQ(device.frame.sampledResources.size(), 2);
    EXPECT_EQ(device.frame.sampledResources[0].textures, resources.textures);
    EXPECT_EQ(device.frame.sampledResources[1].textures, resources.textures);
    EXPECT_EQ(device.frame.indexedDraws, 2);
    EXPECT_EQ(path->preparations, 2);
    EXPECT_EQ(
        device.events, (std::vector<std::string>{
                           "busy", "busy", "submit", "submit", "idle", "destroy"
                       })
    );
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

TEST(RenderViews, ReportsPreparationErrorsAndAcceptsFramesWithoutPasses) {
    class TestPath final : public sl::RenderPath {
       public:
        explicit TestPath(bool returnEmpty) : m_returnEmpty(returnEmpty) {}

        sl::Result<sl::FramePlan> prepare(
            sl::RenderRequest, const ShaderLookup&
        ) const override {
            if (m_returnEmpty) {
                return sl::FramePlan{};
            }
            return sl::Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unsupported by fixture path"
            );
        }

       private:
        bool m_returnEmpty;
    };

    for (const bool returnEmpty : {false, true}) {
        RecordingDevice device;
        sl::Renderer renderer{{}, device};
        const auto r = renderer.submit(
            {.views = {{.target = sl::SurfaceHandle{0}}}}, TestPath{returnEmpty}
        );
        if (returnEmpty) {
            ASSERT_TRUE(r);
            EXPECT_EQ(
                renderer.processPendingFrame(), sl::FrameProgress::consumed
            );
            EXPECT_TRUE(device.frame.targets.empty());
        } else {
            ASSERT_FALSE(r);
            EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
            EXPECT_EQ(r.error().message(), "Unsupported by fixture path");
        }
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    }
}

TEST(RenderViews, RejectsInvalidBatchRangesBeforeQueueing) {
    class InvalidPath final : public sl::RenderPath {
       public:
        sl::Result<sl::FramePlan> prepare(
            sl::RenderRequest, const ShaderLookup&
        ) const override {
            return sl::FramePlan{
                .passes = {{
                    .description =
                        {.colorAttachments =
                             {{.target = sl::SurfaceHandle{0}}}},
                    .batches = {{.itemCount = 1}},
                }},
            };
        }
    };

    RecordingDevice device;
    sl::Renderer renderer{{}, device};
    const auto r = renderer.submit({}, InvalidPath{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Invalid pass draw range");
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

TEST(RenderViews, RecordsOrderedBatchesWithDifferentDepthStatesInOnePass) {
    using namespace sl;
    class BatchPath final : public RenderPath {
       public:
        PassPlan pass;

        Result<FramePlan> prepare(
            RenderRequest request, const ShaderLookup&
        ) const override {
            return FramePlan{
                .items = std::move(request.scene.items), .passes = {pass}
            };
        }
    };
    class BatchDevice final : public RecordingDevice {
       public:
        std::vector<DepthState> depths;

        Result<GraphicsPipelineHandle> createGraphicsPipeline(
            const GraphicsPipelineDescription& description
        ) override {
            depths.push_back(description.depth);
            return GraphicsPipelineHandle{u32(depths.size())};
        }
    };

    BatchDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(u32), "view"}, {1, sizeof(u32), "draw"}
    };
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive) << primitive.error().message();

    const auto first = ShaderParameterBlock::fromValue("draw", u32{1});
    const auto second = ShaderParameterBlock::fromValue("draw", u32{2});
    const auto shared = ShaderParameterBlock::fromValue("view", u32{3});
    const auto makeItem = [&](const ShaderParameterBlock& block) {
        return RenderItem{
            .primitives = {{.primitive = *primitive}},
            .shader = device.shader,
            .parameters = {block},
        };
    };
    RenderRequest request{
        .scene = {
            .items = {
                makeItem(first), makeItem(second), {.shader = device.shader}
            }
        }
    };
    const DepthState write{.compare = DepthCompare::less, .writeEnabled = true};
    const DepthState read{.compare = DepthCompare::equal};
    BatchPath path;
    path.pass = {
        .description =
            {
                .colorAttachments = {{.target = SurfaceHandle{0}}},
                .depthAttachment =
                    PassDepth{
                        .target = WindowDepth{}, .storeOp = StoreOp::discard
                    },
            },
        .parameters = {shared},
        .batches = {
            {.firstItem = 1, .itemCount = 1, .depth = write},
            {.firstItem = 0, .itemCount = 2, .depth = read},
        },
    };
    const auto rejects = [&](std::string_view message) {
        const auto r = renderer.submit(request, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    path.pass.batches.back().itemCount = std::numeric_limits<u64>::max();
    rejects("Invalid pass draw range");
    path.pass.batches.back().itemCount = 2;

    path.pass.batches.front().depth = DepthState{};
    path.pass.description.depthAttachment.reset();
    rejects("Depth testing or writes require a depth attachment");
    path.pass.description.depthAttachment =
        PassDepth{.target = WindowDepth{}, .storeOp = StoreOp::discard};
    path.pass.batches.front().depth = write;

    request.scene.items.front().parameters.clear();
    rejects("Missing shader parameter block: draw");
    request.scene.items.front().parameters = {first};

    // The empty batch selects no draws, but the unused item still needs valid
    // geometry even though no pass supplies its parameters.
    path.pass.batches.push_back({.firstItem = 2});
    auto& unused = request.scene.items.back();
    unused.primitives = {{.primitive = PrimitiveHandle{91, 1}}};
    rejects("Invalid primitive dependency");
    unused.primitives.clear();

    const auto accepted = renderer.submit(request, path);
    ASSERT_TRUE(accepted) << accepted.error().message();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(device.frame.targets.size(), 1);
    EXPECT_EQ(device.frame.depthAttachments.size(), 1);
    EXPECT_EQ(device.frame.indexedDraws, 3);
    EXPECT_EQ(device.depths, (std::vector{write, read}));
    const std::array expected{&second, &first, &second};
    ASSERT_EQ(device.frame.bindings.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto& blocks = device.frame.bindings[i];
        ASSERT_EQ(blocks.size(), 2);
        EXPECT_EQ(blocks.front().bytes, expected[i]->bytes);
        EXPECT_EQ(blocks.back().bytes, shared.bytes);
    }
}

class DepthDependencyPath final : public sl::RenderPath {
   public:
    sl::FramePlan frame;

    sl::Result<sl::FramePlan> prepare(
        sl::RenderRequest, const ShaderLookup&
    ) const override {
        return frame;
    }
};

TEST(RenderViews, RejectsInvalidFrameDepthDependenciesBeforeQueueing) {
    using namespace sl;
    constexpr FrameDepthId id{0};
    constexpr DepthTextureDescription texture{.width = 8, .height = 8};
    constexpr DepthTextureDescription cube{
        .width = 8, .height = 8, .shape = TextureShape::cube
    };
    const FramePassDescription writer{
        .depthAttachment = PassDepth{.target = Depth2D{id}}
    };
    const FramePassDescription reader{
        .colorAttachments = {{.target = SurfaceHandle{0}}},
        .frameDepthReads = {{id, "depthIndex"}},
    };

    RecordingDevice device;
    Renderer renderer{{}, device};
    const auto rejects = [&](std::initializer_list<FramePassDescription> passes,
                             DepthTextureDescription description,
                             std::string_view message) {
        SCOPED_TRACE(message);
        DepthDependencyPath path;
        path.frame.depthTextures = {description};
        for (const auto& pass : passes) {
            path.frame.passes.push_back({.description = pass});
        }
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    };

    rejects(
        {reader}, texture,
        "Frame depth read requires an earlier storing pass: 0"
    );
    rejects(
        {reader, writer}, texture,
        "Frame depth read requires an earlier storing pass: 0"
    );
    auto discarded = writer;
    discarded.depthAttachment->storeOp = StoreOp::discard;
    rejects(
        {discarded, reader}, texture,
        "Frame depth read requires an earlier storing pass: 0"
    );
    rejects({discarded, writer}, texture, "Conflicting frame depth output: 0");

    auto feedback = writer;
    feedback.frameDepthReads = reader.frameDepthReads;
    rejects(
        {feedback}, texture, "Render pass samples its own depth attachment"
    );

    const FramePassDescription face{
        .depthAttachment =
            PassDepth{.target = CubeFaceDepth{id, CubeFace::positiveX}}
    };
    auto cubeReader = reader;
    cubeReader.frameDepthReads.front().expectedShape = TextureShape::cube;
    rejects(
        {face, cubeReader}, cube,
        "Frame depth cube requires six declared storing faces: 0"
    );
    rejects({face, face}, cube, "Conflicting frame depth output: 0");
}

TEST(RenderViews, ChecksActualCubeStoresAfterAcceptingAllDeclaredFaces) {
    using namespace sl;
    constexpr FrameDepthId id{0};
    DepthDependencyPath path;
    path.frame.depthTextures = {
        {.width = 8, .height = 8, .shape = TextureShape::cube},
    };
    for (u32 face = 0; face < cubeFaceCount; ++face) {
        FramePassDescription writer{
            .depthAttachment = PassDepth{
                .target = CubeFaceDepth{id, static_cast<CubeFace>(face)}
            },
        };
        if (face == 0) {
            writer.colorAttachments = {{.target = SurfaceHandle{1}}};
            writer.unavailableSurface = UnavailableSurfacePolicy::skipPass;
        }
        path.frame.passes.push_back({.description = std::move(writer)});
    }
    path.frame.passes.push_back({
        .description = {
            .colorAttachments = {{.target = SurfaceHandle{0}}},
            .frameDepthReads = {{id, "cubeDepth", TextureShape::cube}},
        },
    });

    for (const bool skipWriter : {false, true}) {
        SCOPED_TRACE(skipWriter);
        RecordingDevice device;
        if (skipWriter) {
            device.frame.unavailableTarget = SurfaceHandle{1};
        }
        Renderer renderer{{}, device};
        ASSERT_TRUE(renderer.submit({}, path));
        EXPECT_TRUE(device.frame.depthAcquisitions.empty());
        EXPECT_EQ(renderer.processPendingFrame(), FrameProgress::consumed);
        EXPECT_EQ(device.frame.depthAcquisitions.size(), 1);
        if (skipWriter) {
            EXPECT_EQ(
                device.recordingError.message(),
                "Frame depth cube requires six stored faces: 0"
            );
            EXPECT_EQ(
                device.frame.targets,
                (std::vector<RenderTarget>{SurfaceHandle{1}})
            );
        } else {
            EXPECT_FALSE(device.recordingError.valid());
            EXPECT_EQ(
                device.frame.targets,
                (std::vector<RenderTarget>{SurfaceHandle{1}, SurfaceHandle{0}})
            );
        }
    }
}

TEST(RenderViews, RejectsUndeclaredFrameDepthReadsAndWritesBeforeQueueing) {
    using namespace sl;
    class DepthPath final : public RenderPath {
       public:
        explicit DepthPath(FramePassDescription pass)
            : m_pass(std::move(pass)) {}

        Result<FramePlan> prepare(
            RenderRequest, const ShaderLookup&
        ) const override {
            return FramePlan{
                .passes = {{.description = m_pass}},
                .depthTextures = {{.width = 8, .height = 8}},
            };
        }

       private:
        FramePassDescription m_pass;
    };

    constexpr FrameDepthId missing{1};
    const DepthPath writer{
        {.depthAttachment = PassDepth{.target = Depth2D{missing}}}
    };
    const DepthPath reader{{
        .colorAttachments = {{.target = SurfaceHandle{0}}},
        .frameDepthReads = {{missing, "depthIndex"}},
    }};
    RecordingDevice device;
    Renderer renderer{{}, device};
    for (const auto* path : {&writer, &reader}) {
        const auto r = renderer.submit({}, *path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), "Undeclared frame depth texture: 1");
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    }
}

TEST(Bloom, AppendsFiltersAfterExistingFrameTargetsAndItems) {
    using namespace sl;
    constexpr BloomFilterShaders shaders{.extract = {1, 1}, .blur = {2, 1}};
    constexpr PrimitiveHandle triangle{3, 1};
    constexpr u64 firstItem = 5;
    constexpr FrameColorId source{1};
    constexpr ShaderHandle sceneShader{4, 1};
    FramePlan frame{
        .passes = {{
            .description =
                {
                    .colorAttachments =
                        {{.target = source, .loadOp = LoadOp::clear}},
                },
            .batches = {{.firstItem = 0, .itemCount = firstItem}},
        }},
        .colorTextures = {
            {.width = 64, .height = 64}, {.width = 9, .height = 7}
        },
    };
    frame.items.resize(firstItem, RenderItem{.shader = sceneShader});

    Bloom::Inputs inputs{
        .source = {2}, .fullscreenTriangle = triangle, .shaders = shaders
    };
    const auto missing = Bloom::append(frame, inputs);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().message(), "Undeclared bloom source");
    ASSERT_EQ(frame.colorTextures.size(), 2);
    ASSERT_EQ(frame.items.size(), firstItem);
    ASSERT_EQ(frame.passes.size(), 1);

    inputs.source = source;
    const auto bloom = Bloom::append(frame, inputs);
    ASSERT_TRUE(bloom) << bloom.error().message();
    EXPECT_EQ(*bloom, FrameColorId{4});
    ASSERT_EQ(frame.colorTextures.size(), 5);
    ASSERT_EQ(frame.items.size(), firstItem + 3);
    ASSERT_EQ(frame.passes.size(), 4);
    EXPECT_EQ(frame.items[firstItem - 1].shader, sceneShader);
    const std::array expectedShaders{
        shaders.extract, shaders.blur, shaders.blur
    };
    for (size_t i = 0; i < expectedShaders.size(); ++i) {
        const auto& pass = frame.passes[i + 1];
        const auto& outputs = pass.description.colorAttachments;
        ASSERT_EQ(outputs.size(), 1);
        const auto* output = std::get_if<FrameColorId>(&outputs.front().target);
        ASSERT_NE(output, nullptr);
        ASSERT_EQ(*output, FrameColorId{2 + i});
        EXPECT_EQ(
            frame.colorTextures[output->value],
            (ColorTextureDescription{.width = 5, .height = 4})
        );
        const auto& reads = pass.description.frameColorReads;
        ASSERT_EQ(reads.size(), 1);
        EXPECT_EQ(reads.front().id, FrameColorId{1 + i});
        ASSERT_EQ(pass.batches.size(), 1);
        const auto& batch = pass.batches.front();
        ASSERT_EQ(batch.firstItem, firstItem + i);
        EXPECT_EQ(batch.itemCount, 1);
        const auto& item = frame.items[batch.firstItem];
        EXPECT_EQ(item.shader, expectedShaders[i]);
        ASSERT_EQ(item.primitives.size(), 1);
        EXPECT_EQ(item.primitives.front().primitive, triangle);
    }
    EXPECT_TRUE(frame.items[firstItem].parameters.empty());
    const std::array blurAxes{Vec4i{1, 0, 0, 0}, Vec4i{0, 1, 0, 0}};
    for (size_t i = 0; i < blurAxes.size(); ++i) {
        const auto& parameters = frame.items[firstItem + 1 + i].parameters;
        const auto axis =
            ShaderParameterBlock::fromValue("bloomAxis", blurAxes[i]);
        ASSERT_EQ(parameters.size(), 1);
        EXPECT_EQ(parameters.front().name, axis.name);
        EXPECT_EQ(parameters.front().bytes, axis.bytes);
    }
}

TEST(ToneMapping, ValidatesExposureBeforeAppendingTheDraw) {
    using namespace sl;
    constexpr auto belowRange = 1.0f / 32.0f;
    constexpr FrameColorId sceneColor{0};
    constexpr ShaderHandle sceneShader{3};
    constexpr u64 sceneDrawCount = 4;
    constexpr ToneMapping::Inputs inputs{
        .destination = {0}, .sceneColor = sceneColor, .bloomColor = sceneColor
    };
    FramePlan scene{
        .passes = {{
            .description =
                {
                    .colorAttachments =
                        {{.target = sceneColor, .loadOp = LoadOp::clear}},
                },
            .batches = {{.firstItem = 0, .itemCount = sceneDrawCount}},
        }},
        .colorTextures = {{.width = 13, .height = 8}},
    };
    scene.items.resize(sceneDrawCount, RenderItem{.shader = sceneShader});
    for (const auto exposure :
         {belowRange, -1.0f, 0.0f, 17.0f, std::numeric_limits<f32>::infinity(),
          std::numeric_limits<f32>::quiet_NaN()}) {
        const auto r =
            ToneMapping::append(scene, inputs, {.exposure = exposure});
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        ASSERT_EQ(scene.passes.size(), 1);
        ASSERT_EQ(scene.items.size(), sceneDrawCount);
    }

    for (const auto exposure : {1.0f / 16.0f, 1.0f, 16.0f}) {
        auto frame = scene;
        const auto r = ToneMapping::append(
            frame, inputs,
            {.shader = {5}, .fullscreenTriangle = {7}, .exposure = exposure}
        );
        ASSERT_TRUE(r) << r.error().message();
        ASSERT_EQ(frame.passes.size(), 2);
        ASSERT_EQ(frame.items.size(), sceneDrawCount + 1);
        EXPECT_EQ(frame.items[sceneDrawCount - 1].shader, sceneShader);
        const auto& pass = frame.passes.back();
        ASSERT_EQ(pass.batches.size(), 1);
        const auto& batch = pass.batches.front();
        ASSERT_EQ(batch.firstItem, sceneDrawCount);
        EXPECT_EQ(batch.itemCount, 1);
        EXPECT_EQ(batch.depth, DepthState{});
        ASSERT_EQ(pass.description.frameColorReads.size(), 2);
        EXPECT_EQ(pass.description.frameColorReads.front().id, sceneColor);
        EXPECT_EQ(pass.description.frameColorReads.back().id, sceneColor);
        const auto& item = frame.items[batch.firstItem];
        EXPECT_EQ(item.shader, ShaderHandle{5});
        ASSERT_EQ(item.primitives.size(), 1);
        EXPECT_EQ(item.primitives.front().primitive, PrimitiveHandle{7});
        ASSERT_EQ(item.parameters.size(), 1);
        const auto expected = ShaderParameterBlock::fromValue(
            "toneMapping", Vec4f{exposure, 0.f, 0.f, 0.f}
        );
        EXPECT_EQ(item.parameters.front().bytes, expected.bytes);
    }
}

class TestColorPath final : public sl::RenderPath {
   public:
    static constexpr sl::ColorTextureDescription color{
        .width = 8, .height = 16
    };
    sl::FramePassDescription writer{
        .colorAttachments = {
            {.target = sl::FrameColorId{0}, .loadOp = sl::LoadOp::clear}
        },
    };
    sl::FramePassDescription reader{
        .colorAttachments = {{.target = sl::SurfaceHandle{0}}},
        .frameColorReads = {{{0}, "colorIndex"}},
    };
    sl::Opt<sl::FramePassDescription> secondWriter;
    std::vector<sl::ShaderParameterBlock> readerParameters;
    bool readFirst{false};
    bool duplicateWriter{false};
    std::vector<sl::DepthTextureDescription> depthTextures;

    void addSecondColor() {
        secondWriter = sl::FramePassDescription{
            .colorAttachments = {
                {.target = sl::FrameColorId{1}, .loadOp = sl::LoadOp::clear}
            }
        };
        reader.frameColorReads.push_back({{1}, "secondColorIndex"});
    }

    sl::Result<sl::FramePlan> prepare(
        sl::RenderRequest request, const ShaderLookup&
    ) const override {
        sl::FramePlan frame{
            .items = std::move(request.scene.items),
            .passes = {{.description = writer}},
            .depthTextures = depthTextures,
            .colorTextures = {color},
        };
        if (duplicateWriter) {
            frame.passes.push_back({.description = writer});
        }
        if (secondWriter) {
            frame.passes.push_back({.description = *secondWriter});
            frame.colorTextures.push_back(color);
        }
        frame.passes.push_back({
            .description = reader,
            .parameters = readerParameters,
            .batches = {{.itemCount = frame.items.size()}},
        });
        if (readFirst) {
            std::swap(frame.passes.front(), frame.passes.back());
        }
        return frame;
    }
};

TEST(FrameColor, BindsNamedStoredTargetsAfterRetryingABusySlot) {
    using namespace sl;
    RecordingDevice device;
    device.busyAttempts = 1;
    device.shaderDescription.uniforms = {
        {0, sizeof(Vec4u), "colorIndex"},
        {2, sizeof(f32), "exposure"},
        {3, sizeof(Vec4u), "secondColorIndex"},
        {4, sizeof(Vec4u), "firstColorAlias"},
        {5, sizeof(Vec4u), "depthIndex"},
    };
    device.shaderDescription.resourceTables = {
        {"resources", 1, 256, {{ShaderResourceKind::colorTexture, 32, 0, 8, 0}}}
    };
    Config config;
    config.renderer.maxTextures = 32;
    Renderer renderer{config, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const auto exposure = ShaderParameterBlock::fromValue("exposure", 1.0f);
    const RenderRequest request{
        .scene = {
            .items = {
                {.primitives = {{.primitive = *primitive}},
                 .shader = device.shader,
                 .parameters = {exposure}}
            }
        }
    };
    TestColorPath path;
    path.addSecondColor();
    path.reader.frameColorReads.push_back({{0}, "firstColorAlias"});
    path.reader.frameDepthReads = {{{0}, "depthIndex"}};
    path.writer.depthAttachment = PassDepth{.target = Depth2D{{0}}};
    path.depthTextures = {
        {.width = TestColorPath::color.width,
         .height = TestColorPath::color.height}
    };
    ASSERT_TRUE(renderer.submit(request, path));
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.targets.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid());

    EXPECT_EQ(
        device.frame.colorAcquisitions,
        (std::vector{TestColorPath::color, TestColorPath::color})
    );
    EXPECT_EQ(device.frame.depthAcquisitions, path.depthTextures);
    const auto depth = device.frame.frameDepthTexture;
    const auto texture = device.frame.frameColorTexture;
    const TextureHandle secondTexture{texture.id + 1, texture.generation};
    EXPECT_EQ(
        device.frame.targets,
        (std::vector<RenderTarget>{texture, secondTexture, SurfaceHandle{0}})
    );
    ASSERT_EQ(device.frame.sampledResources.size(), 1);
    EXPECT_EQ(
        device.frame.sampledResources.front().textures,
        (std::vector{depth, texture, secondTexture})
    );
    ASSERT_EQ(device.frame.bindings.size(), 1);
    const std::array expected{
        exposure,
        ShaderParameterBlock::fromValue("depthIndex", Vec4u{depth.id, 1, 0, 0}),
        colorTextureParameter(
            path.reader.frameColorReads[0].parameterName, texture.id
        ),
        colorTextureParameter(
            path.reader.frameColorReads[1].parameterName, secondTexture.id
        ),
        colorTextureParameter(
            path.reader.frameColorReads[2].parameterName, texture.id
        ),
    };
    const auto& blocks = device.frame.bindings.front();
    ASSERT_EQ(blocks.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(blocks[i].name, expected[i].name);
        EXPECT_EQ(blocks[i].bytes, expected[i].bytes);
    }
    EXPECT_EQ(device.frame.indexedDraws, 1);
}

TEST(FrameColor, RejectsInvalidProducerAndReadDeclarationsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    const auto rejects = [&](const TestColorPath& path,
                             std::string_view message) {
        SCOPED_TRACE(message);
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    };
    TestColorPath path;
    path.writer.colorAttachments.front().target = FrameColorId{1};
    rejects(path, "Invalid frame color output");
    path = {};
    path.addSecondColor();
    path.reader.frameColorReads.back().id = {2};
    rejects(path, "Invalid frame color read");
    path.reader.frameColorReads.back().id = {1};
    path.reader.frameColorReads.back().parameterName.clear();
    rejects(path, "Invalid frame color read");
    path = {};
    path.writer.frameColorReads = path.reader.frameColorReads;
    rejects(path, "Render pass samples its own frame color attachment");
    path = {};
    path.addSecondColor();
    path.secondWriter->frameColorReads = path.reader.frameColorReads;
    rejects(path, "Render pass samples its own frame color attachment");
    path = {};
    path.duplicateWriter = true;
    rejects(path, "Invalid frame color output");
    path = {};
    path.writer.colorAttachments.front().loadOp = LoadOp::load;
    rejects(path, "Invalid frame color output");
    path = {};
    path.writer.colorAttachments.push_back(
        path.reader.colorAttachments.front()
    );
    rejects(path, "Invalid frame color output");
    path = {};
    path.readFirst = true;
    rejects(path, "Frame color read requires an earlier storing pass");
    path = {};
    path.addSecondColor();
    path.secondWriter->colorAttachments.front().storeOp = StoreOp::discard;
    rejects(path, "Frame color read requires an earlier storing pass");
    path = {};
    path.writer.depthAttachment =
        PassDepth{.target = WindowDepth{}, .storeOp = StoreOp::discard};
    rejects(path, "Frame color output cannot use surface depth");
    path = {};
    path.writer.depthAttachment = PassDepth{.target = Depth2D{{0}}};
    path.depthTextures = {{.width = 8, .height = 8}};
    rejects(path, "Frame depth and color target sizes must match");
}

TEST(FrameColor, RejectsCollisionsWithNamedViewAndDepthBlocks) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    TestColorPath path;
    path.addSecondColor();
    const auto rejects = [&](std::string_view name) {
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(
            r.error().message(),
            Str{"Duplicate view parameter block: "} + Str{name}
        );
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    };

    path.reader.frameColorReads.back().parameterName = "colorIndex";
    rejects("colorIndex");
    path.reader.frameColorReads.back().parameterName = "secondColorIndex";
    path.readerParameters = {
        ShaderParameterBlock::fromValue("secondColorIndex", Vec4u{})
    };
    rejects("secondColorIndex");
    path.readerParameters.clear();
    path.depthTextures = {
        {.width = path.color.width, .height = path.color.height}
    };
    path.writer.depthAttachment = PassDepth{.target = Depth2D{{0}}};
    path.reader.frameDepthReads = {{{0}, "secondColorIndex"}};
    rejects("secondColorIndex");
}

TEST(FrameColor, RejectsIncompatibleShaderBlocksAndColorArrays) {
    using namespace sl;
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(Vec4u), "colorIndex"},
        {2, sizeof(Vec4u), "secondColorIndex"},
    };
    const ShaderResourceTable colorTable{
        "resources",
        1,
        512,
        {{ShaderResourceKind::colorTexture, resourceTableCapacity, 0, 8, 0}}
    };
    Renderer renderer{{}, device};
    RenderRequest request{.scene = {.items = {{.shader = device.shader}}}};
    TestColorPath path;
    path.addSecondColor();
    const auto rejects = [&](std::string_view message) {
        SCOPED_TRACE(message);
        const auto r = renderer.submit(request, path);
        ASSERT_FALSE(r);
        EXPECT_NE(r.error().message().find(message), std::string::npos);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    rejects("requires a color texture array");
    device.shaderDescription.resourceTables = {colorTable};
    auto& array =
        device.shaderDescription.resourceTables.front().arrays.front();
    array.kind = ShaderResourceKind::depthTexture;
    rejects("requires a color texture array");
    array.kind = ShaderResourceKind::colorTexture;
    --array.count;
    rejects("cannot cover the texture table");
    ++array.count;
    path.reader.frameColorReads.back().parameterName = "missingIndex";
    rejects("Unknown shader parameter block");
    path.reader.frameColorReads.back().parameterName = "secondColorIndex";
    device.shaderDescription.uniforms.back().size = sizeof(u32);
    rejects("size mismatch");
    device.shaderDescription.uniforms.back().size = sizeof(Vec4u);
    request.scene.items.front().parameters = {colorTextureParameter(
        path.reader.frameColorReads.back().parameterName, 0
    )};
    rejects("Duplicate shader parameter block");
}

TEST(FrameColor, RejectsAReadAfterTheProducerWasSkipped) {
    using namespace sl;
    TestColorPath path;
    path.addSecondColor();
    path.secondWriter->unavailableSurface = UnavailableSurfacePolicy::skipPass;
    const auto noDraw =
        [](RenderPassEncoder&,
           std::span<const FrameTextureBinding>) -> Result<void> { return {}; };
    sl::test::PassSequence graph;
    graph.addRenderPass(path.writer, noDraw);
    graph.addRenderPass(*path.secondWriter, noDraw);
    graph.addRenderPass(path.reader, noDraw);

    CapturedFrame frame;
    const std::array colors{TestColorPath::color, TestColorPath::color};
    ASSERT_TRUE(graph.record(frame, {}, colors));
    frame.targets.clear();
    frame.colorAcquisitions.clear();
    const auto first = frame.frameColorTexture;
    const TextureHandle second{first.id + 1, first.generation};
    frame.unavailableTarget = second;
    const auto r = graph.record(frame, {}, colors);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Frame color producer was skipped");
    EXPECT_EQ(frame.targets, (std::vector<RenderTarget>{first, second}));
}

TEST(FramePassRecorder, PublishesOneCubeAfterAllFacesStoreInTheCurrentRecording) {
    using namespace sl;
    constexpr std::array faces{
        CubeFace::positiveX, CubeFace::negativeX, CubeFace::positiveY,
        CubeFace::negativeY, CubeFace::positiveZ, CubeFace::negativeZ,
    };
    constexpr std::array depthTextures{DepthTextureDescription{
        .width = 8, .height = 8, .shape = TextureShape::cube
    }};
    constexpr FrameDepthId cube{0};
    constexpr SurfaceHandle skippableSurface{3};
    const FrameDepthRead read{cube, "cubeDepth", TextureShape::cube};
    const auto recordFace =
        [](RenderPassEncoder&,
           std::span<const FrameTextureBinding>) -> Result<void> { return {}; };

    sl::test::PassSequence graph;
    for (const auto face : faces) {
        FramePassDescription pass{
            .depthAttachment = PassDepth{.target = CubeFaceDepth{cube, face}},
        };
        if (face == CubeFace::negativeZ) {
            pass.colorAttachments.push_back({.target = skippableSurface});
            pass.unavailableSurface = UnavailableSurfacePolicy::skipPass;
        }
        graph.addRenderPass(std::move(pass), recordFace);
    }
    struct Sample {
        TextureHandle texture;
        ShaderParameterBlock parameter;
    };
    std::vector<Sample> received;
    const auto recordRead =
        [&](RenderPassEncoder&,
            std::span<const FrameTextureBinding> bindings) -> Result<void> {
        for (const auto& binding : bindings) {
            received.push_back({binding.texture, textureParameter(binding)});
        }
        return {};
    };
    graph.addRenderPass({.frameDepthReads = {read}}, recordRead);

    CapturedFrame frame;
    auto r = graph.record(frame, depthTextures);
    ASSERT_TRUE(r) << r.error().message();
    ASSERT_EQ(frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(frame.depthAcquisitions.front(), depthTextures.front());
    ASSERT_EQ(frame.depthAttachments.size(), faces.size());
    for (u64 i = 0; i < faces.size(); ++i) {
        const auto& attachment = frame.depthAttachments[i];
        const auto* target = std::get_if<DepthCubeFace>(&attachment.target);
        ASSERT_NE(target, nullptr);
        EXPECT_EQ(target->texture, frame.frameDepthTexture);
        EXPECT_EQ(target->face, faces[i]);
        EXPECT_EQ(attachment.storeOp, StoreOp::store);
    }
    ASSERT_EQ(received.size(), 1);
    EXPECT_EQ(received.front().texture, frame.frameDepthTexture);
    const auto parameter = ShaderParameterBlock::fromValue(
        read.parameterName, Vec4u{frame.frameDepthTexture.id, 1, 0, 0}
    );
    EXPECT_EQ(received.front().parameter.name, parameter.name);
    EXPECT_EQ(received.front().parameter.bytes, parameter.bytes);

    received.clear();
    frame.unavailableTarget = skippableSurface;
    r = graph.record(frame, depthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Frame depth cube requires six stored faces: 0"
    );
    EXPECT_EQ(frame.depthAcquisitions.size(), 2);
    EXPECT_TRUE(received.empty());

    sl::test::PassSequence discardedCube;
    for (const auto face : faces) {
        discardedCube.addRenderPass(
            {.depthAttachment =
                 PassDepth{
                     .target = CubeFaceDepth{cube, face},
                     .storeOp = face == CubeFace::negativeZ ? StoreOp::discard
                                                            : StoreOp::store
                 }},
            recordFace
        );
    }
    discardedCube.addRenderPass({.frameDepthReads = {read}}, recordRead);
    const auto discarded = discardedCube.record(frame, depthTextures);
    ASSERT_FALSE(discarded);
    EXPECT_EQ(
        discarded.error().message(), "Invalid frame depth store operation"
    );
    EXPECT_TRUE(received.empty());
}

TEST(RenderViews, ResolvesFrameDepthAfterABusySlotAndBindsItToTheConsumer) {
    using namespace sl;
    class DepthPath final : public RenderPath {
       public:
        Result<FramePlan> prepare(
            RenderRequest request, const ShaderLookup&
        ) const override {
            constexpr FrameDepthId id{0};
            const PassDepth output{.target = Depth2D{id}, .clearDepth = 0.5f};
            const FramePassDescription reader{
                .colorAttachments = {{.target = SurfaceHandle{0}}},
                .frameDepthReads = {{id, "depthIndex"}},
            };
            return FramePlan{
                .items = std::move(request.scene.items),
                .passes =
                    {
                        {.description = {.depthAttachment = output}},
                        {.description = reader, .batches = {{.itemCount = 1}}},
                    },
                .depthTextures = {{.width = 8, .height = 16}},
            };
        }
    };

    RecordingDevice device;
    device.busyAttempts = 1;
    device.shaderDescription.uniforms = {{0, sizeof(u32), "depthIndex"}};
    Renderer renderer{{}, device};
    const DepthPath path;
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const RenderItem item{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    const RenderRequest request{.scene = {.items = {item}}};

    const auto invalid = renderer.submit(request, path);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    device.shaderDescription.uniforms.front().size = sizeof(Vec4u);
    ASSERT_TRUE(renderer.submit(request, path));
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAttachments.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    ASSERT_EQ(device.frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(
        device.frame.depthAcquisitions.front(),
        (DepthTextureDescription{.width = 8, .height = 16})
    );
    ASSERT_EQ(device.frame.depthAttachments.size(), 1);
    const auto& attachment = device.frame.depthAttachments.front();
    const auto* target = std::get_if<DepthTexture2D>(&attachment.target);
    ASSERT_NE(target, nullptr);
    EXPECT_EQ(target->texture, device.frame.frameDepthTexture);
    EXPECT_EQ(attachment.storeOp, StoreOp::store);
    EXPECT_FLOAT_EQ(attachment.clearDepth, 0.5f);
    ASSERT_EQ(device.frame.sampledResources.size(), 1);
    EXPECT_EQ(
        device.frame.sampledResources.front().textures,
        (std::vector{device.frame.frameDepthTexture})
    );
    ASSERT_EQ(device.frame.bindings.size(), 1);
    ASSERT_EQ(device.frame.bindings.front().size(), 1);
    const auto expected =
        ShaderParameterBlock::fromValue("depthIndex", Vec4u{19, 1, 0, 0});
    EXPECT_EQ(device.frame.bindings.front().front().bytes, expected.bytes);
}

constexpr sl::ShaderHandle rigidDepthShader{10, 1};
constexpr sl::ShaderHandle litShader{11, 1};
constexpr sl::ShaderHandle unlitShader{12, 1};
constexpr sl::ShaderHandle shadowedLitShader{13, 1};
constexpr sl::ForwardPointShadowSettings testPointShadows{
    .sampler = {4, 1},
    .resolution = 16,
};

const sl::ForwardShadowSettings testShadowSettings{
    .rigidDepth = rigidDepthShader,
    .shaders =
        {
            {litShader,
             {.supportsRigidDepth = true, .receiver = shadowedLitShader}},
            {unlitShader, {.supportsRigidDepth = true}},
        },
    .coverage = {.shadowDistance = 8.0f, .casterReach = 2.0f},
    .resolution = 32,
};

using ShadowPrograms =
    std::unordered_map<sl::ShaderHandle, sl::ShaderDescription>;

ShadowPrograms makeShadowPrograms() {
    using namespace sl;
    const ShaderDescription color{
        .entryPoints =
            {{ShaderStage::vertex, "vertexMain"},
             {ShaderStage::fragment, "fragmentMain"}},
        .vertexInputs = ShaderVertexInputs{},
        .uniforms = {{0, sizeof(TransformParameters), "transform"}},
    };
    auto caster = color;
    caster.entryPoints.erase(ShaderStage::fragment);
    caster.uniforms.push_back({1, sizeof(Mat4f), "shadowView"});
    auto receiver = color;
    receiver.uniforms.push_back({1, sizeof(Mat4f), "shadowView"});
    receiver.uniforms.push_back({2, sizeof(Vec4u), "shadowDepth"});
    receiver.resourceTables = {
        {.arrays = {{.kind = ShaderResourceKind::depthTexture}}}
    };

    return {
        {litShader, color},
        {unlitShader, color},
        {rigidDepthShader, std::move(caster)},
        {shadowedLitShader, std::move(receiver)}
    };
}

sl::Result<sl::FramePlan> prepareShadowFrame(
    sl::RenderRequest request, const ShadowPrograms& programs,
    const sl::ForwardShadowSettings& settings = testShadowSettings
) {
    return sl::ForwardRenderPath{settings}.prepare(
        std::move(request), [&](sl::ShaderHandle handle) {
            const auto found = programs.find(handle);
            return found == programs.end() ? nullptr : &found->second;
        }
    );
}

sl::RenderRequest shadowRequest(sl::PrimitiveHandle primitive) {
    using namespace sl;
    const auto transform =
        ShaderParameterBlock::fromValue("transform", TransformParameters{});
    const CameraMatrices camera{
        .viewToClip =
            glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 20.0f),
    };
    return {
        .scene =
            {
                .items =
                    {
                        {.primitives = {{.primitive = primitive}},
                         .shader = litShader,
                         .parameters = {transform}},
                        {.primitives =
                             {{.primitive = primitive,
                               .indexRange = IndexRange{6, 6}}},
                         .shader = unlitShader,
                         .parameters = {transform},
                         .castsShadows = true},
                    },
                .directionalLights =
                    {std::make_shared<const DirectionalLight>()},
            },
        .views = {{.target = SurfaceHandle{0}, .camera = camera}},
    };
}

TEST(ForwardShadows, SharesDrawsAndFitsIndependentMapsForTypedViews) {
    using namespace sl;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto secondCamera = *request.views.front().camera;
    secondCamera.worldToView = glm::translate(Mat4f{1.0f}, Vec3f{5, 0, 0});
    request.views.push_back(
        {.target = SurfaceHandle{1}, .camera = secondCamera}
    );
    request.views.push_back({.target = SurfaceHandle{2}});
    auto custom = request.scene.items.back();
    custom.shader = ShaderHandle{40, 1};
    request.scene.items.push_back(custom);

    const auto frame = prepareShadowFrame(request, makeShadowPrograms());
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 5);
    ASSERT_EQ(frame->items.size(), 7);
    const auto& firstDepth = frame->passes[0];
    const auto& firstOpaque = frame->passes[1];
    const auto& secondDepth = frame->passes[2];
    const auto& secondOpaque = frame->passes[3];
    const auto& ordinary = frame->passes[4];

    EXPECT_EQ(firstDepth.batches.at(0).itemCount, 1);
    EXPECT_EQ(
        secondDepth.batches.at(0).firstItem, firstDepth.batches.at(0).firstItem
    );
    const auto& caster = frame->items[firstDepth.batches.at(0).firstItem];
    EXPECT_EQ(caster.shader, rigidDepthShader);
    EXPECT_EQ(caster.primitives, request.scene.items[1].primitives);
    EXPECT_EQ(
        caster.parameters.front().bytes,
        request.scene.items[1].parameters.front().bytes
    );
    EXPECT_EQ(firstOpaque.batches.at(0).itemCount, 3);
    EXPECT_EQ(
        secondOpaque.batches.at(0).firstItem,
        firstOpaque.batches.at(0).firstItem
    );
    EXPECT_EQ(
        frame->items[firstOpaque.batches.at(0).firstItem].shader,
        shadowedLitShader
    );
    EXPECT_EQ(
        frame->items[firstOpaque.batches.at(0).firstItem + 1].shader,
        unlitShader
    );
    EXPECT_EQ(
        frame->items[firstOpaque.batches.at(0).firstItem + 2].shader,
        custom.shader
    );

    ASSERT_TRUE(firstDepth.description.depthAttachment);
    ASSERT_TRUE(secondDepth.description.depthAttachment);
    const auto& first = *firstDepth.description.depthAttachment;
    const auto& second = *secondDepth.description.depthAttachment;
    const auto firstId = std::get<Depth2D>(first.target).id.value;
    const auto secondId = std::get<Depth2D>(second.target).id.value;
    EXPECT_EQ(firstId, 0);
    EXPECT_EQ(secondId, 1);
    ASSERT_EQ(frame->depthTextures.size(), 2);
    for (const auto& texture : frame->depthTextures) {
        EXPECT_EQ(texture.width, testShadowSettings.resolution);
        EXPECT_EQ(texture.height, testShadowSettings.resolution);
    }
    ASSERT_EQ(firstOpaque.description.frameDepthReads.size(), 1);
    ASSERT_EQ(secondOpaque.description.frameDepthReads.size(), 1);
    EXPECT_EQ(
        firstOpaque.description.frameDepthReads.front().id.value, firstId
    );
    EXPECT_EQ(
        secondOpaque.description.frameDepthReads.front().id.value, secondId
    );
    EXPECT_NE(
        firstDepth.parameters.front().bytes,
        secondDepth.parameters.front().bytes
    );
    for (const auto index : {0, 2}) {
        const auto& producer = frame->passes[index];
        const auto& receiver = frame->passes[index + 1];
        const auto projection = std::ranges::find(
            receiver.parameters, "shadowView", &ShaderParameterBlock::name
        );
        ASSERT_NE(projection, receiver.parameters.end());
        EXPECT_EQ(projection->bytes, producer.parameters.front().bytes);
    }
    EXPECT_TRUE(ordinary.description.frameDepthReads.empty());
    EXPECT_EQ(frame->items[ordinary.batches.at(0).firstItem].shader, litShader);
}

TEST(ForwardShadows, ResolvesMultipleReceiverProgramsIndependentlyOfCasting) {
    using namespace sl;
    constexpr ShaderHandle alternateColor{20, 1};
    constexpr ShaderHandle alternateReceiver{21, 1};
    auto programs = makeShadowPrograms();
    programs.emplace(alternateColor, programs.at(litShader));
    programs.emplace(alternateReceiver, programs.at(shadowedLitShader));
    auto settings = testShadowSettings;
    settings.shaders[alternateColor].receiver = alternateReceiver;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto alternate = request.scene.items.front();
    alternate.shader = alternateColor;
    alternate.castsShadows = true;
    request.scene.items.push_back(std::move(alternate));

    const auto frame =
        prepareShadowFrame(std::move(request), programs, settings);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 2);
    ASSERT_EQ(frame->items.size(), 4);
    EXPECT_EQ(frame->passes[0].batches.at(0).itemCount, 1);
    const auto& opaque = frame->passes[1];
    ASSERT_EQ(opaque.batches.at(0).itemCount, 3);
    EXPECT_EQ(opaque.batches.at(0).firstItem, 0);
    EXPECT_EQ(
        frame->items[opaque.batches.at(0).firstItem].shader, shadowedLitShader
    );
    EXPECT_EQ(
        frame->items[opaque.batches.at(0).firstItem + 1].shader, unlitShader
    );
    EXPECT_EQ(
        frame->items[opaque.batches.at(0).firstItem + 2].shader,
        alternateReceiver
    );
}

TEST(ForwardShadows, RejectsIncompatibleReceiverProgramsDuringPreparation) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto settings = testShadowSettings;
    settings.shaders.at(litShader).receiver = unlitShader;
    const auto request = shadowRequest(PrimitiveHandle{1, 1});
    const auto ordinary = prepareShadowFrame(request, programs, settings);
    ASSERT_FALSE(ordinary);
    EXPECT_EQ(ordinary.error().code(), kc::ErrorCode::invalidArgument);

    auto& receiver = programs.at(shadowedLitShader);
    receiver.resourceTables.clear();
    const auto missingDepthTable = prepareShadowFrame(request, programs);
    EXPECT_FALSE(missingDepthTable);
}

sl::ShaderDescription withPointShadowInputs(sl::ShaderDescription shader) {
    using namespace sl;
    const std::array uniforms{
        ShaderUniform{
            3, sizeof(ForwardPointLightParameters), "forwardPointLight"
        },
        ShaderUniform{
            4, sizeof(PointShadowParameters), "pointShadowParameters"
        },
        ShaderUniform{5, sizeof(FrameDepthTextureIndex), "pointShadowDepth"},
    };
    shader.uniforms.append_range(uniforms);
    shader.resourceTables.push_back({
        .arrays = {
            {.kind = ShaderResourceKind::depthCube},
            {.kind = ShaderResourceKind::sampler,
             .count = resourceTableCapacity}
        },
    });
    return shader;
}

TEST(ForwardShadows, SuppliesDisabledPointInputsToACombinedReceiver) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    receiver = withPointShadowInputs(receiver);
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    request.scene.pointLights.push_back(PointLight{});
    request.views.push_back({.target = SurfaceHandle{1}});

    const auto frame = prepareShadowFrame(request, programs);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 3);
    ASSERT_EQ(frame->depthTextures.size(), 1);
    const auto& shadowed = frame->passes[1];
    const auto& ordinary = frame->passes[2];
    EXPECT_EQ(
        frame->items[shadowed.batches.at(0).firstItem].shader, shadowedLitShader
    );
    EXPECT_EQ(frame->items[ordinary.batches.at(0).firstItem].shader, litShader);
    ASSERT_EQ(shadowed.description.frameDepthReads.size(), 1);
    EXPECT_EQ(
        shadowed.description.frameDepthReads.front().parameterName,
        "shadowDepth"
    );

    const std::array disabled{
        ShaderParameterBlock::fromValue(
            "pointShadowDepth", FrameDepthTextureIndex{}
        ),
        ShaderParameterBlock::fromValue(
            "pointShadowParameters", PointShadowParameters{}
        ),
    };
    for (const auto& block : disabled) {
        const auto found = std::ranges::find(
            shadowed.parameters, block.name, &ShaderParameterBlock::name
        );
        ASSERT_NE(found, shadowed.parameters.end());
        EXPECT_EQ(found->bytes, block.bytes);
        EXPECT_FALSE(
            std::ranges::contains(
                ordinary.parameters, block.name, &ShaderParameterBlock::name
            )
        );
    }
    EXPECT_TRUE(frame->resources.samplers.empty());
}

TEST(ForwardShadows, RejectsIncompletePointShadowReceiverInputs) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    const auto directional = receiver;
    receiver = withPointShadowInputs(directional);
    const auto request = shadowRequest(PrimitiveHandle{1, 1});
    receiver.uniforms.back().size = 4;
    EXPECT_FALSE(prepareShadowFrame(request, programs));

    receiver = withPointShadowInputs(directional);
    receiver.uniforms.pop_back();
    EXPECT_FALSE(prepareShadowFrame(request, programs));

    receiver = withPointShadowInputs(directional);
    receiver.resourceTables.back().arrays.pop_back();
    EXPECT_FALSE(prepareShadowFrame(request, programs));
}

TEST(ForwardShadows, APointOnlyReceiverDoesNotTriggerDirectionalPasses) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    programs.at(shadowedLitShader) =
        withPointShadowInputs(programs.at(litShader));
    programs.erase(rigidDepthShader);
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    request.scene.items.back().parameters.clear();

    const auto frame = prepareShadowFrame(request, programs);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 1);
    EXPECT_EQ(frame->items.front().shader, litShader);
    EXPECT_TRUE(frame->depthTextures.empty());
}

TEST(
    ForwardShadows,
    SharesOnePointCubeAcrossViewsAndKeepsDirectionalMapsPerCamera
) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    receiver = withPointShadowInputs(receiver);
    auto settings = testShadowSettings;
    settings.point = testPointShadows;

    for (const bool sun : {false, true}) {
        for (const bool point : {false, true}) {
            SCOPED_TRACE(
                ::testing::Message() << "sun=" << sun << ", point=" << point
            );
            auto request = shadowRequest(PrimitiveHandle{1, 1});
            if (not sun) {
                request.scene.directionalLights.clear();
            }
            auto& pointLight = request.scene.pointLights.emplace_back();
            if (not point) {
                pointLight.castsShadows = false;
            }
            auto secondCamera = *request.views.front().camera;
            secondCamera.worldToView =
                glm::translate(Mat4f{1.0f}, Vec3f{5, 0, 0});
            request.views.push_back(
                {.target = SurfaceHandle{1}, .camera = secondCamera}
            );
            request.views.push_back({.target = SurfaceHandle{2}});
            const auto frame = prepareShadowFrame(request, programs, settings);
            ASSERT_TRUE(frame) << frame.error().message();
            ASSERT_EQ(
                frame->depthTextures.size(),
                unsigned(point) + 2u * unsigned(sun)
            );
            ASSERT_EQ(
                frame->passes.size(),
                3u + 6u * unsigned(point) + 2u * unsigned(sun)
            );

            const auto firstCameraPass = 6u * unsigned(point) + unsigned(sun);
            const auto secondCameraPass = firstCameraPass + 1u + unsigned(sun);
            const auto& cameraView = frame->passes[firstCameraPass];
            const auto& secondCameraView = frame->passes[secondCameraPass];
            const auto& otherView = frame->passes.back();
            const std::array cameraPasses{firstCameraPass, secondCameraPass};
            for (size_t i = 0; i < cameraPasses.size(); ++i) {
                const auto passIndex = cameraPasses[i];
                const auto& pass = frame->passes[passIndex];
                const auto& reads = pass.description.frameDepthReads;
                ASSERT_EQ(reads.size(), unsigned(sun) + unsigned(point));
                EXPECT_EQ(
                    frame->items[pass.batches.at(0).firstItem].shader,
                    sun || point ? shadowedLitShader : litShader
                );
                if (sun) {
                    const auto& shadow = frame->passes[passIndex - 1];
                    ASSERT_TRUE(shadow.description.depthAttachment);
                    const FrameDepthId depth{unsigned(point) + i};
                    EXPECT_EQ(reads.front().id, depth);
                    EXPECT_EQ(
                        shadow.batches.at(0).firstItem,
                        frame->passes.front().batches.at(0).firstItem
                    );
                    EXPECT_EQ(
                        std::get<Depth2D>(
                            shadow.description.depthAttachment->target
                        )
                            .id,
                        depth
                    );
                }
            }
            const auto& cameraLessReceiver =
                frame->items.at(otherView.batches.at(0).firstItem);
            EXPECT_EQ(
                cameraLessReceiver.shader, point ? shadowedLitShader : litShader
            );
            EXPECT_EQ(
                otherView.description.frameDepthReads.size(), unsigned(point)
            );
            EXPECT_EQ(frame->resources.samplers.size(), unsigned(point));
            if (not point) {
                continue;
            }

            ASSERT_EQ(frame->depthTextures.front().shape, TextureShape::cube);
            EXPECT_EQ(
                frame->depthTextures.front().width, testPointShadows.resolution
            );
            for (u32 i = 0; i < 6; ++i) {
                const auto& faceWriter = frame->passes[i];
                ASSERT_TRUE(faceWriter.description.depthAttachment);
                const auto& output = *faceWriter.description.depthAttachment;
                const auto* cube = std::get_if<CubeFaceDepth>(&output.target);
                ASSERT_NE(cube, nullptr);
                EXPECT_EQ(cube->id.value, 0u);
                EXPECT_EQ(u32(cube->face), i);
                EXPECT_EQ(
                    faceWriter.batches.at(0).firstItem,
                    frame->passes.front().batches.at(0).firstItem
                );
            }
            const auto checkCubeRead = [](const PassPlan& pass) {
                ASSERT_FALSE(pass.description.frameDepthReads.empty());
                const auto& read = pass.description.frameDepthReads.back();
                EXPECT_EQ(read.id.value, 0u);
                EXPECT_EQ(read.expectedShape, TextureShape::cube);
                EXPECT_EQ(read.parameterName, "pointShadowDepth");
            };
            checkCubeRead(cameraView);
            checkCubeRead(secondCameraView);
            checkCubeRead(otherView);
            EXPECT_FALSE(
                std::ranges::contains(
                    otherView.parameters, "pointShadowDepth",
                    &ShaderParameterBlock::name
                )
            );
            EXPECT_EQ(
                cameraView.batches.at(0).firstItem,
                otherView.batches.at(0).firstItem
            );
            EXPECT_EQ(
                cameraLessReceiver.sampledResources.samplers,
                std::vector{testPointShadows.sampler}
            );
            const PointShadowParameters configuredPoint{
                .nearPlane = testPointShadows.nearPlane,
                .receiverBias = testPointShadows.receiverBias,
                .samplerIndex = testPointShadows.sampler.id,
            };
            const std::array expected{
                ShaderParameterBlock::fromValue("shadowView", Mat4f{1.0f}),
                ShaderParameterBlock::fromValue(
                    "shadowDepth", FrameDepthTextureIndex{}
                ),
                ShaderParameterBlock::fromValue(
                    "pointShadowParameters", configuredPoint
                ),
            };
            for (const auto& block : expected) {
                const auto found = std::ranges::find(
                    otherView.parameters, block.name,
                    &ShaderParameterBlock::name
                );
                ASSERT_NE(found, otherView.parameters.end());
                EXPECT_EQ(found->bytes, block.bytes);
            }
        }
    }
}

TEST(ForwardShadows, ValidatesPointSettingsOnlyWhenAReceiverCanUseTheMap) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    const auto directionalOnly = receiver;
    auto settings = testShadowSettings;
    settings.point = testPointShadows;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    request.scene.directionalLights.clear();
    request.scene.pointLights.push_back(PointLight{.castsShadows = true});

    const auto ordinary = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(ordinary) << ordinary.error().message();
    EXPECT_TRUE(ordinary->depthTextures.empty());
    receiver = withPointShadowInputs(directionalOnly);

    settings.point->nearPlane = request.scene.pointLights.front().range;
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));
    settings.point = testPointShadows;
    settings.point->sampler = {};
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));
    settings.point = testPointShadows;
    settings.point->receiverBias = -1.0f;
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));
    settings.point = testPointShadows;
    settings.point->resolution = 0;
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));

    request.scene.pointLights.front().intensity = 0.0f;
    const auto dark = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(dark) << dark.error().message();
    EXPECT_TRUE(dark->depthTextures.empty());
    request.scene.pointLights.front().intensity = 1.0f;
    request.scene.items.back().castsShadows = false;
    const auto withoutCasters = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(withoutCasters) << withoutCasters.error().message();
    EXPECT_TRUE(withoutCasters->depthTextures.empty());
}

TEST(ForwardShadows, AddsThePointSamplerOnlyToPointCapableReceivers) {
    using namespace sl;
    constexpr ShaderHandle pointColor{20, 1};
    constexpr ShaderHandle pointReceiver{21, 1};
    auto programs = makeShadowPrograms();
    programs.emplace(pointColor, programs.at(litShader));
    programs.emplace(
        pointReceiver, withPointShadowInputs(programs.at(litShader))
    );
    auto settings = testShadowSettings;
    settings.shaders[pointColor] = {
        .supportsRigidDepth = true, .receiver = pointReceiver
    };
    settings.point = testPointShadows;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto pointItem = request.scene.items.front();
    pointItem.shader = pointColor;
    pointItem.castsShadows = true;
    request.scene.items.push_back(std::move(pointItem));
    request.scene.pointLights.push_back(PointLight{.castsShadows = true});

    const auto frame = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 8);
    const auto& opaque = frame->passes.back();
    EXPECT_EQ(opaque.batches.at(0).itemCount, 3u);
    EXPECT_EQ(
        frame->items[opaque.batches.at(0).firstItem].shader, shadowedLitShader
    );
    EXPECT_TRUE(frame->items[opaque.batches.at(0).firstItem]
                    .sampledResources.samplers.empty());
    const auto& point = frame->items[opaque.batches.at(0).firstItem + 2];
    EXPECT_EQ(point.shader, pointReceiver);
    EXPECT_EQ(
        point.sampledResources.samplers, (std::vector{testPointShadows.sampler})
    );
    EXPECT_EQ(frame->resources.samplers, point.sampledResources.samplers);

    const auto& casterBatch = frame->passes.front().batches.at(0);
    ASSERT_EQ(casterBatch.itemCount, 2);
    const auto& pointCaster = frame->items.at(casterBatch.firstItem + 1);
    EXPECT_EQ(pointCaster.shader, rigidDepthShader);
    EXPECT_EQ(pointCaster.primitives, point.primitives);
    EXPECT_TRUE(pointCaster.sampledResources.samplers.empty());
}

TEST(ForwardShadows, OmitsDepthWorkWithoutAConsumerOrContributingCaster) {
    using namespace sl;
    const auto request = shadowRequest(PrimitiveHandle{1, 1});
    const ForwardRenderPath enabled{testShadowSettings};
    const auto expectOrdinary = [](const ForwardRenderPath& path,
                                   RenderRequest input) {
        const auto frame = path.prepare(std::move(input), {});
        ASSERT_TRUE(frame) << frame.error().message();
        ASSERT_EQ(frame->passes.size(), 1);
        EXPECT_EQ(frame->items.size(), 2);
        EXPECT_TRUE(frame->depthTextures.empty());
        const auto& pass = frame->passes.front().description;
        ASSERT_TRUE(pass.depthAttachment);
        const auto& depth = *pass.depthAttachment;
        EXPECT_TRUE(std::holds_alternative<WindowDepth>(depth.target));
        EXPECT_EQ(depth.storeOp, StoreOp::discard);
        EXPECT_TRUE(pass.frameDepthReads.empty());
    };
    expectOrdinary(ForwardRenderPath{}, request);
    auto without = request;
    without.scene.directionalLights.clear();
    expectOrdinary(enabled, without);
    without = request;
    without.scene.directionalLights = {std::make_shared<const DirectionalLight>(
        DirectionalLight{.intensity = 0.0f}
    )};
    expectOrdinary(enabled, without);
    without = request;
    without.scene.items.front().primitives.clear();
    expectOrdinary(enabled, without);
    without = request;
    without.scene.items.back().castsShadows = false;
    expectOrdinary(enabled, without);
    without = request;
    without.views.front().camera.reset();
    expectOrdinary(enabled, without);
}

TEST(ForwardShadows, RejectsMissingCasterTransformAndInvalidMapResolution) {
    using namespace sl;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto settings = testShadowSettings;
    settings.resolution = 0;
    const auto programs = makeShadowPrograms();
    const auto invalidMap = prepareShadowFrame(request, programs, settings);
    ASSERT_FALSE(invalidMap);
    EXPECT_EQ(invalidMap.error().code(), kc::ErrorCode::invalidArgument);

    request.scene.items.back().parameters.clear();
    const auto missingTransform = prepareShadowFrame(request, programs);
    ASSERT_FALSE(missingTransform);
    EXPECT_EQ(
        missingTransform.error().message(),
        "Shadow caster requires a transform block"
    );
}

class ShadowDevice final : public RecordingDevice {
   public:
    ShadowPrograms programs = makeShadowPrograms();

    const sl::ShaderDescription* getShaderDescription(
        sl::ShaderHandle handle
    ) const override {
        const auto program = programs.find(handle);
        return program == programs.end() ? nullptr : &program->second;
    }
    void destroyShader(sl::ShaderHandle handle) override {
        events.push_back("destroy shader");
        EXPECT_EQ(programs.erase(handle), 1);
    }
};

TEST(ForwardSkybox, AppendsOneSkyBatchPerCameraAfterOpaqueDraws) {
    using namespace sl;
    constexpr SkyboxBackground sky{
        .texture = {3, 1},
        .sampler = {4, 1},
        .shader = {5, 1},
        .fullscreenTriangle = {6, 1},
    };
    const ShaderDescription skyShader{
        .entryPoints = {
            {ShaderStage::vertex, "vertexMain"},
            {ShaderStage::fragment, "fragmentMain"}
        },
    };
    const RenderPath::ShaderLookup lookup = [&](ShaderHandle handle) {
        return handle == sky.shader ? &skyShader : nullptr;
    };
    const CameraMatrices camera{
        .viewToClip = glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 50.0f),
    };
    auto turn = camera;
    turn.worldToView = glm::rotate(Mat4f{1.0f}, 1.0f, Vec3f{0, 1, 0});
    const RenderRequest request{
        .scene = {.items = {{.shader = {1}}}, .background = sky},
        .views = {
            {.target = {0}, .camera = camera},
            {.target = {1}},
            {.target = {2}, .camera = turn},
        },
    };
    const auto frame = ForwardRenderPath{}.prepare(request, lookup);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 3);
    ASSERT_EQ(frame->items.size(), 3);
    EXPECT_TRUE(frame->colorTextures.empty());
    EXPECT_TRUE(frame->depthTextures.empty());
    EXPECT_EQ(frame->resources.textures, std::vector{sky.texture});
    EXPECT_EQ(frame->resources.samplers, std::vector{sky.sampler});
    ASSERT_EQ(frame->passes[1].batches.size(), 1);
    EXPECT_EQ(frame->passes[1].batches.front().firstItem, 0);
    const std::array cameraPasses{0u, 2u};
    for (const auto i : cameraPasses) {
        const auto& pass = frame->passes[i];
        ASSERT_EQ(pass.batches.size(), 2);
        EXPECT_EQ(pass.batches.front().firstItem, 0);
        EXPECT_EQ(
            pass.batches.back().depth,
            (DepthState{.compare = DepthCompare::equal})
        );
        EXPECT_EQ(pass.batches.back().itemCount, 1);
        const auto& item = frame->items.at(pass.batches.back().firstItem);
        EXPECT_EQ(item.shader, sky.shader);
        EXPECT_FALSE(item.castsShadows);
        ASSERT_EQ(item.textureRequirements.size(), 1);
        EXPECT_EQ(
            item.textureRequirements.front().kind, ShaderResourceKind::colorCube
        );
    }
    EXPECT_NE(
        frame->items[1].parameters.front().bytes,
        frame->items[2].parameters.front().bytes
    );
}

TEST(ForwardSkybox, DrawsIntoHdrBeforeBloomAndPreservesShadowPasses) {
    using namespace sl;
    constexpr SkyboxBackground sky{
        .texture = {3, 1},
        .sampler = {4, 1},
        .shader = {15, 1},
        .fullscreenTriangle = {6, 1},
    };
    auto programs = makeShadowPrograms();
    programs.emplace(
        sky.shader, ShaderDescription{
                        .entryPoints = {
                            {ShaderStage::vertex, "vertexMain"},
                            {ShaderStage::fragment, "fragmentMain"}
                        },
                    }
    );
    const RenderPath::ShaderLookup lookup =
        [&](ShaderHandle handle) -> const ShaderDescription* {
        const auto entry = programs.find(handle);
        return entry == programs.end() ? nullptr : &entry->second;
    };
    auto request = shadowRequest({1, 1});
    request.scene.background = sky;
    request.views.front().drawableSize = {80, 60};
    ForwardRenderPathBuilder builder;
    builder.useToneMapping({.shader = {16}, .fullscreenTriangle = {6, 1}})
        .enableShadows(testShadowSettings);
    for (const bool bloom : {false, true}) {
        SCOPED_TRACE(bloom);
        if (bloom) {
            builder.enableBloom({.filters = {.extract = {17}, .blur = {18}}});
        }
        const auto path = builder.build();
        ASSERT_TRUE(path) << path.error().message();
        const auto frame = path->prepare(request, lookup);
        ASSERT_TRUE(frame) << frame.error().message();
        ASSERT_EQ(frame->passes.size(), bloom ? 6 : 3);
        ASSERT_EQ(frame->passes[0].batches.size(), 1);
        ASSERT_TRUE(frame->passes[0].description.depthAttachment);
        const auto& scene = frame->passes[1];
        ASSERT_EQ(scene.batches.size(), 2);
        ASSERT_EQ(scene.description.colorAttachments.size(), 1);
        ASSERT_TRUE(scene.description.depthAttachment);
        ASSERT_FALSE(frame->passes[2].description.frameColorReads.empty());
        EXPECT_EQ(
            std::get<FrameColorId>(
                scene.description.colorAttachments.front().target
            ),
            FrameColorId{0}
        );
        EXPECT_EQ(scene.description.depthAttachment->storeOp, StoreOp::discard);
        EXPECT_EQ(
            frame->items.at(scene.batches.back().firstItem).shader, sky.shader
        );
        EXPECT_EQ(
            frame->passes[2].description.frameColorReads.front().id,
            FrameColorId{0}
        );
        const auto& composite = frame->passes.back();
        EXPECT_EQ(composite.description.colorAttachments.size(), 1);
        const auto& compositeReads = composite.description.frameColorReads;
        ASSERT_EQ(compositeReads.size(), 2);
        EXPECT_EQ(compositeReads[0].id, FrameColorId{0});
        const FrameColorId bloomInput{bloom ? 3u : 0u};
        EXPECT_EQ(compositeReads[1].id, bloomInput);
    }
}

TEST(ForwardSkybox, RejectsInvalidCameraRaysAndShader) {
    using namespace sl;
    constexpr ShaderHandle skyShader{5, 1};
    ShaderDescription shader{
        .entryPoints = {{ShaderStage::vertex, "vertexMain"}},
    };
    const RenderPath::ShaderLookup lookup = [&](ShaderHandle) {
        return &shader;
    };
    RenderRequest request{
        .scene = {.background = SkyboxBackground{.shader = skyShader}},
        .views = {{.target = {0}, .camera = CameraMatrices{}}},
    };
    const auto rejects = [&](std::string_view message) {
        const auto frame = ForwardRenderPath{}.prepare(request, lookup);
        ASSERT_FALSE(frame);
        EXPECT_EQ(frame.error().message(), message);
    };
    rejects("Skybox requires a graphics shader");

    shader.entryPoints.emplace(ShaderStage::fragment, "fragmentMain");
    auto& camera = *request.views.front().camera;
    camera.viewToClip = Mat4f{0.0f};
    rejects("Invalid skybox camera projection");
    Mat4f clipToView{1.0f};
    clipToView[0].w = 2.0f;
    camera.viewToClip = glm::inverse(clipToView);
    rejects("Invalid skybox camera projection");

    camera.viewToClip = glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 50.0f);
    camera.worldToView = glm::scale(Mat4f{1.0f}, Vec3f{1e-30f, 1.0f, 1e30f});
    rejects("Skybox camera ray is out of range");
}

TEST(ForwardHdr, DrawsOpaqueIntoMatchingColorAndDepthBeforeToneMapping) {
    using namespace sl;
    const auto hdr =
        ForwardRenderPathBuilder{}
            .useToneMapping({.shader = {2}, .fullscreenTriangle = {3}})
            .build();
    ASSERT_TRUE(hdr) << hdr.error().message();
    const SurfaceHandle surface{2};
    const Vec4f clear{0.25f, 0.5f, 2.0f, 1.0f};
    const auto sceneBlock =
        ShaderParameterBlock::fromValue("scene", Vec4f{0.5f});
    const CameraMatrices camera{.worldToView = Mat4f{2.0f}};
    DiffuseIrradiance irradiance;
    irradiance.coefficients[0] = Vec3f{1, 2, 3};
    const RenderRequest request{
        .scene =
            {.items = {{.shader = ShaderHandle{1}}},
             .diffuseIrradiance = irradiance},
        .views = {{
            .target = surface,
            .parameters = {sceneBlock},
            .camera = camera,
            .drawableSize = {80, 60},
        }},
        .clearColor = clear,
    };

    const auto frame = hdr->prepare(request, {});
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 2);
    ASSERT_EQ(frame->items.size(), 2);
    EXPECT_EQ(frame->items[0].shader, ShaderHandle{1});
    EXPECT_EQ(frame->items[1].shader, ShaderHandle{2});
    EXPECT_EQ(
        frame->colorTextures,
        (std::vector<ColorTextureDescription>{{.width = 80, .height = 60}})
    );
    EXPECT_EQ(
        frame->depthTextures,
        (std::vector<DepthTextureDescription>{{.width = 80, .height = 60}})
    );

    const auto& opaque = frame->passes[0];
    ASSERT_EQ(opaque.description.colorAttachments.size(), 1);
    const auto& sceneColor = opaque.description.colorAttachments.front();
    EXPECT_EQ(sceneColor.clearColor, clear);
    EXPECT_EQ(sceneColor.storeOp, StoreOp::store);
    ASSERT_TRUE(opaque.description.depthAttachment);
    const auto& depth = *opaque.description.depthAttachment;
    EXPECT_EQ(std::get<Depth2D>(depth.target).id.value, 0);
    EXPECT_EQ(depth.storeOp, StoreOp::discard);
    EXPECT_EQ(opaque.batches.at(0).depth.compare, DepthCompare::less);
    EXPECT_TRUE(opaque.batches.at(0).depth.writeEnabled);
    EXPECT_EQ(opaque.batches.at(0).firstItem, 0);
    EXPECT_EQ(opaque.batches.at(0).itemCount, 1);
    ASSERT_EQ(opaque.parameters.size(), 5);
    std::array<Vec4f, diffuseIrradianceCoefficientCount> packed{};
    packed[0] = Vec4f{1, 2, 3, 0};
    EXPECT_EQ(opaque.parameters.back().name, "diffuseIrradiance");
    EXPECT_EQ(
        opaque.parameters.back().bytes,
        ShaderParameterBlock::fromValue("diffuseIrradiance", packed).bytes
    );
    EXPECT_EQ(opaque.parameters[0].bytes, sceneBlock.bytes);
    EXPECT_EQ(
        opaque.parameters[1].bytes,
        ShaderParameterBlock::fromValue("view", camera).bytes
    );

    const auto& composite = frame->passes[1];
    const auto& reads = composite.description.frameColorReads;
    ASSERT_EQ(reads.size(), 2);
    EXPECT_EQ(reads.front().parameterName, "sceneColorIndex");
    EXPECT_EQ(reads.back().parameterName, "bloomColorIndex");
    for (const auto& read : reads) {
        EXPECT_EQ(read.id, std::get<FrameColorId>(sceneColor.target));
    }
    ASSERT_EQ(composite.description.colorAttachments.size(), 1);
    const auto& output = composite.description.colorAttachments.front();
    EXPECT_EQ(std::get<SurfaceHandle>(output.target), surface);
    EXPECT_EQ(output.storeOp, StoreOp::store);
    EXPECT_EQ(composite.batches.at(0).firstItem, 1);
    EXPECT_EQ(composite.batches.at(0).itemCount, 1);
}

TEST(ForwardHdr, RejectsInvalidViewsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    const auto hdr = ForwardRenderPathBuilder{}.useToneMapping({}).build();
    ASSERT_TRUE(hdr) << hdr.error().message();
    const auto rejects = [&](const RenderRequest& request,
                             std::string_view message) {
        const auto r = renderer.submit(request, *hdr);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.drawableAcquisitions.empty());
    };
    rejects({}, "HDR requires exactly one view");
    rejects(
        {.views = {{.target = {0}}, {.target = {1}}}},
        "HDR requires exactly one view"
    );
    rejects({.views = {{.target = {0}}}}, "Invalid color texture description");
}

TEST(ForwardRenderPathBuilder, ValidatesSettingsOnBuild) {
    using namespace sl;
    ForwardRenderPathBuilder builder;
    builder.enableBloom({});
    const auto missingToneMapping = builder.build();
    ASSERT_FALSE(missingToneMapping);
    EXPECT_EQ(
        missingToneMapping.error().message(), "Bloom requires tone mapping"
    );

    builder.useToneMapping({});
    for (const f32 strength :
         {-0.1f, 1.1f, std::numeric_limits<f32>::infinity(),
          std::numeric_limits<f32>::quiet_NaN()}) {
        const auto path = builder.enableBloom({.strength = strength}).build();
        ASSERT_FALSE(path);
        EXPECT_EQ(
            path.error().message(),
            "Bloom strength must be finite and in [0, 1]"
        );
    }

    const auto invalidExposure =
        builder.disableBloom().useToneMapping({.exposure = 0.0f}).build();
    ASSERT_FALSE(invalidExposure);
    EXPECT_EQ(invalidExposure.error().code(), kc::ErrorCode::invalidArgument);
}

TEST(ForwardRenderPathBuilder, BloomToggleKeepsExistingPathsAndShader) {
    using namespace sl;
    constexpr ShaderHandle composite{2};
    const ToneMappingSettings toneMapping{
        .shader = composite, .fullscreenTriangle = {3}
    };
    const BloomSettings bloom{.filters = {.extract = {4}, .blur = {5}}};
    const RenderRequest request{
        .views = {{.target = {0}, .drawableSize = {3, 5}}}
    };
    ForwardRenderPathBuilder builder;
    const auto hdr = builder.useToneMapping(toneMapping).build();
    ASSERT_TRUE(hdr) << hdr.error().message();
    const auto withBloom = builder.enableBloom(bloom).build();
    ASSERT_TRUE(withBloom) << withBloom.error().message();
    const auto withoutBloom = builder.disableBloom().build();
    ASSERT_TRUE(withoutBloom) << withoutBloom.error().message();
    const auto direct = builder.useSurfaceOutput().build();
    ASSERT_TRUE(direct) << direct.error().message();

    const auto directFrame = direct->prepare(request, {});
    ASSERT_TRUE(directFrame) << directFrame.error().message();
    EXPECT_EQ(directFrame->passes.size(), 1);
    EXPECT_TRUE(directFrame->colorTextures.empty());

    for (const ForwardRenderPath* path : {&*hdr, &*withoutBloom, &*withBloom}) {
        const bool usesBloom = path == &*withBloom;
        SCOPED_TRACE(usesBloom);
        const auto frame = path->prepare(request, {});
        ASSERT_TRUE(frame) << frame.error().message();
        EXPECT_EQ(frame->passes.size(), usesBloom ? 5 : 2);
        EXPECT_EQ(frame->colorTextures.size(), usesBloom ? 4 : 1);
        ASSERT_FALSE(frame->items.empty());
        const auto& item = frame->items.back();
        EXPECT_EQ(item.shader, composite);
        const auto& reads = frame->passes.back().description.frameColorReads;
        ASSERT_EQ(reads.size(), 2);
        EXPECT_EQ(reads.front().id, FrameColorId{0});
        EXPECT_EQ(reads.back().id, FrameColorId{usesBloom ? 3u : 0u});
        const auto expected = ShaderParameterBlock::fromValue(
            "toneMapping",
            Vec4f{1.0f, usesBloom ? bloom.strength : 0.0f, 0.0f, 0.0f}
        );
        ASSERT_FALSE(item.parameters.empty());
        EXPECT_EQ(item.parameters.front().bytes, expected.bytes);
    }
}

TEST(ForwardBloom, DefersAllFiltersUntilDrawablePreflightSucceeds) {
    using namespace sl;
    ShadowDevice device;
    constexpr ShaderHandle composite{14, 1};
    constexpr BloomFilterShaders filters{.extract = {15, 1}, .blur = {16, 1}};
    const ShaderResourceTable colorTable{
        "resources",
        0,
        resourceTableCapacity * 8,
        {{ShaderResourceKind::colorTexture, resourceTableCapacity, 0, 8, 0}}
    };
    const ShaderDescription extract{
        .vertexInputs = ShaderVertexInputs{},
        .uniforms = {{1, sizeof(Vec4u), "bloomSource"}},
        .resourceTables = {colorTable},
    };
    auto blur = extract;
    blur.uniforms.push_back({2, sizeof(Vec4i), "bloomAxis"});
    device.programs.emplace(filters.extract, extract);
    device.programs.emplace(filters.blur, std::move(blur));
    device.programs.emplace(
        composite, ShaderDescription{
                       .vertexInputs = ShaderVertexInputs{},
                       .uniforms =
                           {
                               {1, sizeof(Vec4u), "sceneColorIndex"},
                               {2, sizeof(Vec4u), "bloomColorIndex"},
                               {3, sizeof(Vec4f), "toneMapping"},
                           },
                       .resourceTables = {colorTable},
                   }
    );

    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive) << primitive.error().message();
    const ToneMappingSettings toneMapping{
        .shader = composite, .fullscreenTriangle = *primitive
    };
    const auto path = ForwardRenderPathBuilder{}
                          .enableBloom({.filters = filters, .strength = 0.5f})
                          .enableShadows(testShadowSettings)
                          .useToneMapping(toneMapping)
                          .build();
    ASSERT_TRUE(path) << path.error().message();
    auto request = shadowRequest(*primitive);
    request.views.front().drawableSize = {80, 60};
    auto r = renderer.submit(request, *path);
    ASSERT_TRUE(r) << r.error().message();

    device.busyAttempts = 1;
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.drawableAcquisitions.empty());
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(device.frame.drawableAcquisitions.size(), 1);
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());

    device.frame.drawableSize = Vec2u{101, 79};
    r = renderer.submit(request, *path);
    ASSERT_TRUE(r) << r.error().message();
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(device.frame.drawableAcquisitions.size(), 2);
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_TRUE(device.frame.targets.empty());

    request.views.front().drawableSize = *device.frame.drawableSize;
    r = renderer.submit(request, *path);
    ASSERT_TRUE(r) << r.error().message();
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(device.frame.drawableAcquisitions.size(), 3);
    const ColorTextureDescription half{.width = 51, .height = 40};
    EXPECT_EQ(
        device.frame.colorAcquisitions,
        (std::vector<ColorTextureDescription>{
            {.width = 101, .height = 79}, half, half, half
        })
    );
    const auto scene = device.frame.frameColorTexture;
    const TextureHandle bloom{scene.id + 3, scene.generation};
    ASSERT_FALSE(device.frame.sampledResources.empty());
    EXPECT_EQ(
        device.frame.sampledResources.back().textures,
        (std::vector{scene, bloom})
    );
    ASSERT_FALSE(device.frame.bindings.empty());
    const auto& blocks = device.frame.bindings.back();
    const std::array expected{
        ShaderParameterBlock::fromValue(
            "sceneColorIndex", Vec4u{scene.id, 0, 0, 0}
        ),
        ShaderParameterBlock::fromValue(
            "bloomColorIndex", Vec4u{bloom.id, 0, 0, 0}
        ),
    };
    for (const auto& block : expected) {
        const auto bound =
            std::ranges::find(blocks, block.name, &ShaderParameterBlock::name);
        ASSERT_NE(bound, blocks.end());
        EXPECT_EQ(bound->bytes, block.bytes);
    }
    ASSERT_FALSE(device.frame.targets.empty());
    EXPECT_EQ(device.frame.targets.back(), RenderTarget{SurfaceHandle{0}});
}

TEST(ForwardHdr, DropsUnavailableAndResizedFramesBeforeAnyAllocation) {
    using namespace sl;
    ShadowDevice device;
    const ShaderHandle compositeShader{14, 1};
    device.programs.emplace(
        compositeShader, ShaderDescription{
                             .vertexInputs = ShaderVertexInputs{},
                             .uniforms =
                                 {{1, sizeof(Vec4u), "sceneColorIndex"},
                                  {2, sizeof(Vec4f), "toneMapping"},
                                  {3, sizeof(Vec4u), "bloomColorIndex"}},
                             .resourceTables = {
                                 {.arrays = {
                                      {.kind = ShaderResourceKind::colorTexture,
                                       .count = resourceTableCapacity}
                                  }}
                             },
                         }
    );
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive) << primitive.error().message();
    const ToneMappingSettings toneMapping{
        .shader = compositeShader, .fullscreenTriangle = *primitive
    };
    const auto path = ForwardRenderPathBuilder{}
                          .useToneMapping(toneMapping)
                          .enableShadows(testShadowSettings)
                          .build();
    ASSERT_TRUE(path) << path.error().message();
    auto request = shadowRequest(*primitive);
    request.views.front().drawableSize = {80, 60};
    const auto queued = renderer.submit(request, *path);
    ASSERT_TRUE(queued) << queued.error().message();

    device.busyAttempts = 1;
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.drawableAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    ASSERT_EQ(device.frame.drawableAcquisitions.size(), 1);
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());

    const auto resized = renderer.submit(request, *path);
    ASSERT_TRUE(resized) << resized.error().message();
    device.frame.drawableSize = Vec2u{120, 90};
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    ASSERT_EQ(device.frame.drawableAcquisitions.size(), 2);
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_TRUE(device.frame.targets.empty());

    request.views.front().drawableSize = *device.frame.drawableSize;
    const auto recovered = renderer.submit(request, *path);
    ASSERT_TRUE(recovered) << recovered.error().message();
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(
        device.frame.drawableAcquisitions,
        (std::vector<SurfaceHandle>{{0}, {0}, {0}})
    );
    EXPECT_EQ(
        device.frame.colorAcquisitions,
        (std::vector<ColorTextureDescription>{{.width = 120, .height = 90}})
    );
    EXPECT_EQ(
        device.frame.depthAcquisitions,
        (std::vector<DepthTextureDescription>{
            {.width = 32, .height = 32}, {.width = 120, .height = 90}
        })
    );
    ASSERT_EQ(device.frame.depthAttachments.size(), 2);
    EXPECT_EQ(device.frame.depthAttachments.front().storeOp, StoreOp::store);
    EXPECT_EQ(device.frame.depthAttachments.back().storeOp, StoreOp::discard);
    EXPECT_EQ(
        device.frame.targets,
        (std::vector<RenderTarget>{
            device.frame.frameColorTexture, SurfaceHandle{0}
        })
    );
    ASSERT_FALSE(device.frame.sampledResources.empty());
    EXPECT_EQ(
        device.frame.sampledResources.back().textures,
        std::vector{device.frame.frameColorTexture}
    );
}

TEST(
    ForwardShadows,
    AcceptedPointFramesRetainPositionsAndDrainBeforeSamplerRelease
) {
    using namespace sl;
    ShadowDevice device;
    auto& receiver = device.programs.at(shadowedLitShader);
    receiver = withPointShadowInputs(device.programs.at(litShader));
    device.busyAttempts = 1;
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    auto request = shadowRequest(*primitive);
    request.scene.directionalLights.clear();
    request.scene.pointLights.push_back(PointLight{.castsShadows = true});
    auto settings = testShadowSettings;
    settings.point = testPointShadows;
    const ForwardRenderPath path{settings};

    std::vector<Bytes> expected;
    for (const f32 x : {-1.0f, 2.0f}) {
        request.scene.pointLights.front().position.x = x;
        const auto light =
            ForwardPointLightParameters::fromLights(request.scene.pointLights);
        ASSERT_TRUE(light);
        expected.push_back(
            ShaderParameterBlock::fromValue("forwardPointLight", *light).bytes
        );
        const auto queued = renderer.submit(request, path);
        ASSERT_TRUE(queued) << queued.error().message();
    }
    request.scene.pointLights.front().position.x = 9.0f;
    renderer.destroySampler(testPointShadows.sampler);
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(
        device.events, (std::vector<std::string>{
                           "busy", "submit", "submit", "idle", "destroy sampler"
                       })
    );
    ASSERT_EQ(device.frame.depthAcquisitions.size(), 2);

    std::vector<Bytes> observed;
    ASSERT_EQ(
        device.frame.bindings.size(), device.frame.sampledResources.size()
    );
    for (size_t i = 0; i < device.frame.bindings.size(); ++i) {
        const auto& binding = device.frame.bindings[i];
        const auto light = std::ranges::find(
            binding, "forwardPointLight", &ShaderParameterBlock::name
        );
        if (light == binding.end()) {
            continue;
        }
        const auto pointDepth = std::ranges::find(
            binding, "pointShadowDepth", &ShaderParameterBlock::name
        );
        ASSERT_NE(pointDepth, binding.end());
        auto cube = device.frame.frameDepthTexture;
        cube.id += static_cast<u32>(observed.size());
        const auto index = ShaderParameterBlock::fromValue(
            "pointShadowDepth", Vec4u{cube.id, 1, 0, 0}
        );
        EXPECT_EQ(pointDepth->bytes, index.bytes);
        EXPECT_EQ(device.frame.sampledResources[i].textures, std::vector{cube});
        EXPECT_EQ(
            std::ranges::find(
                binding, "shadowDepth", &ShaderParameterBlock::name
            ),
            binding.end()
        );
        observed.push_back(light->bytes);
    }
    EXPECT_EQ(observed, expected);
}

TEST(
    ForwardShadows, CommandsOwnPathsUntilPreparationAndAcceptRefreshedShaders
) {
    using namespace sl;
    ShadowDevice device;
    Renderer renderer{{}, device};
    RendererCommandDispatcher dispatcher{renderer};
    const auto dispatchWithReply = [&](auto command) {
        auto reply = command.completion.get_future();
        dispatcher.dispatch(std::move(command));
        return reply.get();
    };
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    auto request = shadowRequest(*primitive);

    ASSERT_TRUE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path = std::make_shared<const ForwardRenderPath>()
        }
    ));
    auto path = std::make_shared<const ForwardRenderPath>(testShadowSettings);
    const std::weak_ptr<const RenderPath> pathLifetime = path;
    RendererSubmit shadow{.request = request, .path = std::move(path)};
    EXPECT_FALSE(pathLifetime.expired());
    auto invalid = testShadowSettings;
    invalid.shaders.at(litShader).receiver = unlitShader;
    EXPECT_FALSE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path = std::make_shared<const ForwardRenderPath>(invalid)
        }
    ));
    ASSERT_TRUE(dispatchWithReply(std::move(shadow)));
    EXPECT_TRUE(pathLifetime.expired());

    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_EQ(device.frame.indexedDraws, 2);
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(device.frame.indexedDraws, 5);

    constexpr ShaderHandle refreshedLit{litShader.id, litShader.generation + 1};
    device.programs.emplace(refreshedLit, device.programs.at(litShader));
    dispatcher.dispatch(RendererDestroyShader{litShader});
    EXPECT_FALSE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path =
                std::make_shared<const ForwardRenderPath>(testShadowSettings)
        }
    ));

    auto refreshed = testShadowSettings;
    auto registration = refreshed.shaders.extract(litShader);
    registration.key() = refreshedLit;
    refreshed.shaders.insert(std::move(registration));
    request.scene.items.front().shader = refreshedLit;
    ASSERT_TRUE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path = std::make_shared<const ForwardRenderPath>(refreshed)
        }
    ));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(device.frame.depthAcquisitions.size(), 2);
    EXPECT_EQ(device.frame.indexedDraws, 8);
}

TEST(
    ForwardShadows, RetainsSelectedShadersAcrossRetryAndStopsOnProducerFailure
) {
    using namespace sl;
    ShadowDevice device;
    const ForwardRenderPath path{testShadowSettings};
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    auto request = shadowRequest(*primitive);
    request.views.push_back({.target = SurfaceHandle{1}});
    request.views.push_back({.target = SurfaceHandle{0}});

    device.frame.parameterError =
        Error{ErrorCode::renderEncodingFailed, "Producer failed"};
    ASSERT_TRUE(renderer.submit(request, path));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_TRUE(device.frame.targets.empty());
    EXPECT_EQ(device.recordingError.code(), ErrorCode::renderEncodingFailed);
    device.frame.parameterError.reset();
    device.frame.depthAcquisitions.clear();
    device.frame.bindings.clear();
    device.frame.sampledResources.clear();

    device.frame.unavailableTarget = SurfaceHandle{1};
    device.busyAttempts = 1;
    ASSERT_TRUE(renderer.submit(request, path));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    renderer.destroyShader(rigidDepthShader);
    EXPECT_EQ(
        device.events,
        (std::vector<Str>{"busy", "submit", "idle", "destroy shader"})
    );
    EXPECT_EQ(device.frame.indexedDraws, 5);
    ASSERT_EQ(device.frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(
        device.frame.targets,
        (std::vector<RenderTarget>{
            SurfaceHandle{0}, SurfaceHandle{1}, SurfaceHandle{0}
        })
    );
    ASSERT_EQ(device.frame.sampledResources.size(), 5);
    EXPECT_EQ(
        device.frame.sampledResources[1].textures,
        (std::vector{device.frame.frameDepthTexture})
    );
    EXPECT_TRUE(device.frame.sampledResources[2].textures.empty());
    EXPECT_TRUE(device.frame.sampledResources[3].textures.empty());
    ASSERT_EQ(device.frame.bindings.size(), 5);
    const auto& receiverBlocks = device.frame.bindings[1];
    ASSERT_EQ(receiverBlocks.size(), 3);
    EXPECT_EQ(receiverBlocks[0].name, "transform");
    EXPECT_EQ(receiverBlocks[1].name, "shadowView");
    EXPECT_EQ(receiverBlocks[2].name, "shadowDepth");
    const auto shadowIndex = depthTextureParameter(
        "shadowDepth",
        {.textureIndex = device.frame.frameDepthTexture.id, .available = 1}
    );
    EXPECT_EQ(receiverBlocks[2].bytes, shadowIndex.bytes);
    const auto& unlitBlocks = device.frame.bindings[2];
    ASSERT_EQ(unlitBlocks.size(), 1);
    EXPECT_EQ(unlitBlocks.front().name, "transform");
    EXPECT_FALSE(renderer.submit(request, path));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

TEST(RenderExecutor, HandlesCommandsWhileWaitingForAFrameSlot) {
    using namespace sl;
    class FrameRecordingDevice : public RecordingDevice {
       public:
        std::atomic_bool slotAvailable{false};
        std::promise<void> slotBusy;
        std::promise<void> frameRecorded;

        Result<void> trySubmitFrame(RecordFrame record) override {
            if (not slotAvailable.load()) {
                if (events.empty()) {
                    events.push_back("busy");
                    slotBusy.set_value();
                }
                return Error::unexpected(
                    ErrorCode::tooManyFramesInFlight, "busy"
                );
            }
            auto r = RecordingDevice::trySubmitFrame(std::move(record));
            if (r) {
                frameRecorded.set_value();
            }
            return r;
        }
    } device;
    Renderer renderer{{}, device};
    ASSERT_TRUE(renderer.submit({.views = {{.target = SurfaceHandle{0}}}}));

    auto busy = device.slotBusy.get_future();
    auto recorded = device.frameRecorded.get_future();
    RenderExecutor executor{renderer};
    KCORE_DEFER { device.slotAvailable.store(true); };
    executor.start();
    constexpr auto timeout = std::chrono::seconds{2};
    ASSERT_EQ(busy.wait_for(timeout), std::future_status::ready);

    RendererProxy proxy{executor.createSubmitter()};
    auto shader = proxy.createShaderAsync({});
    ASSERT_TRUE(shader);
    ASSERT_EQ(shader->wait_for(timeout), std::future_status::ready);
    EXPECT_TRUE(shader->get());
    EXPECT_EQ(
        recorded.wait_for(std::chrono::milliseconds{0}),
        std::future_status::timeout
    );
    device.slotAvailable.store(true);
    ASSERT_EQ(recorded.wait_for(timeout), std::future_status::ready);

    executor.stop();
    EXPECT_EQ(device.events, (std::vector<std::string>{"busy", "submit"}));
    EXPECT_FALSE(renderer.hasPendingFrames());
}

TEST(RenderViews, ProxyAcknowledgesRetirementAndOtherTargetsStillRender) {
    BusyDevice device;
    sl::Renderer renderer{{}, device};
    const auto target = renderer.attachSurface({});
    ASSERT_TRUE(target);
    const sl::RenderRequest request{.views = {{.target = *target}}};
    ASSERT_TRUE(renderer.submit(request));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);

    sl::RenderExecutor executor{renderer};
    sl::RendererProxy proxy{executor.createSubmitter()};
    executor.start();
    ASSERT_TRUE(proxy.detachSurface(*target));
    EXPECT_EQ(
        device.events,
        (std::vector<std::string>{"busy", "submit", "idle", "destroy surface"})
    );
    const auto r = proxy.submit(request);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);

    const sl::RenderRequest otherRequest{.views = {{.target = {0}}}};
    ASSERT_TRUE(proxy.submit(otherRequest));
    ASSERT_TRUE(proxy.submit(otherRequest));
    ASSERT_TRUE(proxy.flushPendingFrames());
    ASSERT_EQ(device.events.size(), 6);
    EXPECT_EQ(device.events[4], "submit");
    EXPECT_EQ(device.events.back(), "submit");
}

TEST(RenderViews, RecordingErrorStopsTheFrameAndAllowsLaterRequests) {
    RecordingDevice device;
    device.frame.parameterError = sl::Error{
        kc::ErrorCode::invalidArgument, "Injected parameter binding failure"
    };
    sl::Renderer renderer{{}, device};
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderItem item{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    const sl::RenderRequest request{
        .scene = {.items = {item, item}},
        .views = {
            {.target = sl::SurfaceHandle{0}}, {.target = sl::SurfaceHandle{1}}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_EQ(device.recordingError.code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        device.recordingError.message(), "Injected parameter binding failure"
    );
    EXPECT_EQ(device.frame.bindings.size(), 1);
    EXPECT_EQ(device.frame.targets.size(), 1);
    EXPECT_EQ(device.frame.indexedDraws, 0);

    device.frame.parameterError.reset();
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_EQ(device.frame.bindings.size(), 5);
    EXPECT_EQ(device.frame.targets.size(), 3);
    EXPECT_EQ(device.frame.indexedDraws, 4);
}

TEST(TextureUpload, ValidatesLinearHdrCubeLayout) {
    using namespace sl;
    constexpr u32 edge = 2;
    constexpr auto rowBytes = edge * rgba16floatBytesPerPixel;
    constexpr auto faceBytes = rowBytes * edge;
    const TextureUploadData cube{
        .width = edge,
        .height = edge,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(cubeFaceCount * faceBytes),
        .shape = TextureShape::cube,
    };
    const auto layout = cube.layout();
    ASSERT_TRUE(layout) << layout.error().message();
    EXPECT_EQ(layout->bytesPerRow, rowBytes);
    EXPECT_EQ(layout->bytesPerSlice, faceBytes);
    EXPECT_EQ(layout->sliceCount, cubeFaceCount);

    auto invalid = cube;
    invalid.height = 1;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.width = maxTextureDimension2D + 1;
    invalid.height = invalid.width;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.shape = TextureShape::texture2D;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.format = TextureFormat::rgba8unormSrgb;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.pixels.resize((cubeFaceCount - 1) * faceBytes);
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.pixels.push_back(0);
    EXPECT_FALSE(invalid.layout());
}

TEST(TextureBindings, RejectsIncompatibleCubeRequirementsBeforeQueueing) {
    using namespace sl;
    BusyDevice device;
    Renderer renderer{{}, device};
    constexpr TextureHandle texture{1, 2};
    const ShaderResourceDependencies resources{.textures = {texture}};
    RenderRequest request{.resources = resources};
    auto& item = request.scene.items.emplace_back();
    item.shader = device.shader;
    item.textureRequirements = {{texture, ShaderResourceKind::colorCube}};
    const auto rejects = [&](std::string_view message) {
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    rejects("Texture kind requirement needs a declared draw dependency");

    item.sampledResources = resources;
    rejects("Sampled texture kind mismatch");

    device.textureKind = ShaderResourceKind::colorCube;
    rejects("Shader lacks sampled resource array");

    device.shaderDescription.resourceTables = {
        {.arrays = {{.kind = ShaderResourceKind::colorCube, .count = 1}}}
    };
    rejects("Sampled resource index exceeds shader array capacity");

    auto& arrays = device.shaderDescription.resourceTables.front().arrays;
    arrays.front().count = 2;
    request.resources.samplers.push_back(SamplerHandle{1});
    item.sampledResources.samplers = request.resources.samplers;
    rejects("Shader lacks sampled resource array");

    arrays.push_back({.kind = ShaderResourceKind::sampler, .count = 1});
    rejects("Sampled resource index exceeds shader array capacity");
}

TEST(TextureLifetime, DrainsAcceptedCubeDrawsAndWaitsBeforeRelease) {
    RecordingDevice device;
    device.busyAttempts = 2;
    device.textureKind = sl::ShaderResourceKind::colorCube;
    device.shaderDescription.resourceTables = {
        {.arrays = {{.kind = sl::ShaderResourceKind::colorCube, .count = 1}}}
    };
    sl::Renderer renderer{{}, device};
    constexpr sl::TextureHandle cube{0};
    const sl::ShaderResourceDependencies resources{.textures = {cube}};
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderItem item{
        .primitives = {{.primitive = *primitive}},
        .shader = device.shader,
        .sampledResources = resources,
        .textureRequirements = {{cube, sl::ShaderResourceKind::colorCube}},
    };
    const sl::RenderRequest request{
        .scene = {.items = {item}},
        .views = {{.target = {0}}},
        .resources = resources,
    };
    const auto accepted = renderer.submit(request);
    ASSERT_TRUE(accepted) << accepted.error().message();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_EQ(device.frame.indexedDraws, 0);
    renderer.destroyTexture(cube);
    EXPECT_EQ(
        device.events,
        (std::vector<std::string>{"busy", "busy", "submit", "idle", "destroy"})
    );
    EXPECT_EQ(device.frame.indexedDraws, 1);
    ASSERT_EQ(device.frame.sampledResources.size(), 1);
    EXPECT_EQ(
        device.frame.sampledResources.front().textures, resources.textures
    );
    EXPECT_FALSE(renderer.submit(request));
    renderer.destroySampler(sl::SamplerHandle{0});
    EXPECT_EQ(device.events.back(), "destroy sampler");
    EXPECT_EQ(device.events[device.events.size() - 2], "idle");
}

TEST(TextureLifetime, SamplerReleaseAlsoDrainsBeforeWaiting) {
    BusyDevice device;
    sl::Renderer renderer{{}, device};
    sl::RenderRequest request;
    request.resources.samplers = {sl::SamplerHandle{0}};
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    renderer.destroySampler(sl::SamplerHandle{0});
    EXPECT_EQ(
        device.events,
        (std::vector<std::string>{"busy", "submit", "idle", "destroy sampler"})
    );
}

// Exercise the public file-loading boundary with independent reflection
// fixtures.
TEST(ShaderReflection, ReadsTablesAndUniformsAndRejectsMalformedLayouts) {
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("starlight-reflection-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()
         ));
    std::filesystem::create_directory(directory);
    kc::DeferCall cleanup{[&] { std::filesystem::remove_all(directory); }};
    const auto shader = directory / "shader.bin";
    const kc::Path shaderPath{shader.string()};
    const auto missingShader =
        sl::ShaderLoader::loadShaderDescription(shaderPath);
    ASSERT_FALSE(missingShader);
    EXPECT_EQ(missingShader.error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(
        missingShader.error().message(),
        "Shader file not found: " + shaderPath.str()
    );

    const std::array<char, 4> binary{'S', '\0', 'L', '\xFF'};
    std::ofstream(shader, std::ios::binary).write(binary.data(), binary.size());
    const auto missingMetadata =
        sl::ShaderLoader::loadShaderDescription(shaderPath);
    ASSERT_FALSE(missingMetadata);
    EXPECT_EQ(missingMetadata.error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(
        missingMetadata.error().message(),
        "Shader metadata file not found: " + shaderPath.str() + ".json"
    );

    const auto metadata = shader.string() + ".json";
    const auto load = [&](const char* layout) {
        std::ofstream(metadata) << layout;
        return sl::ShaderLoader::loadShaderDescription(
            kc::Path{shader.string()}
        );
    };
    const auto invalidJson = load("{");
    ASSERT_FALSE(invalidJson);
    EXPECT_EQ(invalidJson.error().code(), kc::ErrorCode::jsonParsingError);

    auto description = load(R"({"entryPoints":[],"globalScope":{"parameters":[
        {"name":"resources","binding":{"index":0},"type":{"kind":"parameterBlock","elementVarLayout":{"type":{
            "sizes":[{"kind":"uniform","value":512}],"fields":[
            {"binding":{"offset":0},"type":{"kind":"array","elementCount":64,"uniformStride":8,"elementType":{"kind":"resource","baseShape":"texture2D"}}}
        ]}}}},
        {"name":"draw","binding":{"index":1},"type":{"kind":"constantBuffer","elementVarLayout":{"type":{"sizes":[{"kind":"uniform","value":16}],"fields":[]}}}}
    ]}})");
    ASSERT_TRUE(description) << description.error().message();
    EXPECT_EQ(description->byteCode, (sl::Bytes{'S', 0, 'L', 255}));
    ASSERT_EQ(description->resourceTables.size(), 1);
    EXPECT_EQ(description->resourceTables[0].arrays[0].count, 64);
    EXPECT_EQ(description->resourceTables[0].arrays[0].stride, 8);
    EXPECT_EQ(description->uniforms[0].size, 16);
    auto spirv = load(R"({"entryPoints":[],"globalScope":{"parameters":[
        {"name":"resources","binding":{"kind":"subElementRegisterSpace","index":1},"type":{"kind":"parameterBlock","elementVarLayout":{"type":{
            "sizes":[{"kind":"descriptorTableSlot","value":2}],"fields":[
            {"binding":{"index":0},"type":{"kind":"array","elementCount":64,"elementType":{"kind":"resource","baseShape":"texture2D"}}},
            {"binding":{"index":1},"type":{"kind":"array","elementCount":64,"elementType":{"kind":"samplerState"}}}
        ]}}}}
    ]}})");
    ASSERT_TRUE(spirv) << spirv.error().message();
    EXPECT_EQ(spirv->resourceTables[0].binding, 1);
    EXPECT_EQ(spirv->resourceTables[0].arrays[1].binding, 1);
    EXPECT_EQ(
        spirv->resourceTables[0].arrays[1].kind, sl::ShaderResourceKind::sampler
    );
    EXPECT_FALSE(load(
        R"({"entryPoints":[],"globalScope":{"parameters":[{"name":"broken","binding":{"index":0},"type":{"kind":"parameterBlock"}}]}})"
    ));
    EXPECT_FALSE(load(
        R"({"entryPoints":[],"globalScope":{"parameters":[{"name":"negative","binding":{"index":-1},"type":{"kind":"constantBuffer"}}]}})"
    ));
}

}  // namespace
