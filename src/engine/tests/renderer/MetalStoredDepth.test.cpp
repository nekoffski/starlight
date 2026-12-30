#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <glm/ext/matrix_clip_space.hpp>
#include <ostream>

#include "MetalReadbackRecorder.hh"
#include "MetalTestPipeline.hh"
#include "PassSequence.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/math/CameraMatrices.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"
#include "starlight/platform/metal/MetalRenderPassRecorder.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/DrawParameters.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"
#include "starlight/renderer/lighting/PointShadowProjection.hh"

namespace {
using namespace sl;

constexpr FrameDepthId readbackDepth{0};
constexpr std::array readbackDepthTextures{
    DepthTextureDescription{.width = 8, .height = 8}
};

struct VertexDraw {
    GraphicsPipelineHandle pipeline;
    DeviceBufferHandle vertices;
    u32 vertexCount{3};
};

Result<void> drawVertices(
    RenderPassEncoder& encoder, const VertexDraw& draw,
    std::span<const ShaderParameterBlock> blocks,
    const ShaderResourceDependencies& dependencies = {}
) {
    if (const auto r = encoder.setPipeline(draw.pipeline); not r) {
        return r;
    }
    if (const auto r = encoder.setVertexBuffer({.handle = draw.vertices});
        not r) {
        return r;
    }
    if (const auto r = encoder.setShaderParameters(blocks, dependencies);
        not r) {
        return r;
    }
    return encoder.draw(draw.vertexCount);
}

void expectStoredDepth(
    MetalContext& context, MetalResourcePool& resources,
    MTL::CommandBuffer* commands, MetalRenderPassRecorder& recorder,
    sl::test::PassSequence& graph, TextureHandle image, float expectedCenter
) {
    // The depth handle is outside the smaller color array's index range.
    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct Textures {
            array<texture2d<float>, 1> color;
            array<depth2d<float>, 3> depth;
        };
        struct VertexInput { float2 position [[attribute(0)]]; };
        vertex float4 vertexMain(VertexInput input [[stage_in]]) {
            return float4(input.position, 0, 1);
        }
        fragment float4 fragmentMain(constant Textures& textures [[buffer(0)]],
                                     constant uint4& depthIndex [[buffer(1)]]) {
            constexpr sampler nearest(coord::normalized, filter::nearest);
            return float4(textures.depth[depthIndex.x].sample(nearest,float2(0.5)),
                          textures.depth[depthIndex.x].sample(nearest,float2(0.0625)),
                          textures.color[0].read(uint2(0,0)).r, 1);
        }
    )";
    NS::Error* error = nullptr;
    auto options = NS::TransferPtr(MTL::CompileOptions::alloc()->init());
    options->setLanguageVersion(MTL::LanguageVersion3_0);
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), options.get(),
        &error
    ));
    ASSERT_TRUE(library) << parseMetalError(error);
    const ShaderDescription shader{
        .entryPoints =
            {{ShaderStage::vertex, "vertexMain"},
             {ShaderStage::fragment, "fragmentMain"}},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
        .uniforms = {{1, sizeof(Vec4u), "depthIndex"}},
        .resourceTables = {
            {"textures",
             0,
             32,
             {
                 {ShaderResourceKind::colorTexture, 1, 0, 8, 0},
                 {ShaderResourceKind::depthTexture, 3, 8, 8, 0},
             }}
        },
    };
    const auto readPipeline =
        test::createColorPipeline(resources, library, shader);
    ASSERT_TRUE(readPipeline) << readPipeline.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle);
    auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, 1, 1, false
    );
    outputDescription->setUsage(MTL::TextureUsageRenderTarget);
    auto output =
        NS::TransferPtr(context.device().newTexture(outputDescription));
    ASSERT_TRUE(output);
    auto* reader = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = reader->colorAttachments()->object(0);
    color->setTexture(output.get());
    color->setStoreAction(MTL::StoreActionStore);
    graph.addRenderPass(
        {.colorAttachments = {{.target = SurfaceHandle{0}}},
         .frameDepthReads = {{readbackDepth, "depthIndex"}}},
        [pipeline = *readPipeline, vertices = *triangle, image](
            RenderPassEncoder& encoder,
            std::span<const FrameTextureBinding> depthBindings
        ) -> Result<void> {
            if (const auto r = encoder.setPipeline(pipeline); not r) {
                return r;
            }
            if (const auto r = encoder.setVertexBuffer({.handle = vertices});
                not r) {
                return r;
            }
            if (depthBindings.size() != 1) {
                return Error::unexpected(
                    ErrorCode::renderEncodingFailed,
                    "Expected one depth binding"
                );
            }
            const auto& depth = depthBindings.front();
            const auto parameter = textureParameter(depth);
            const auto r = encoder.setShaderParameters(
                std::span(&parameter, 1), {.textures = {image, depth.texture}}
            );
            if (not r) {
                return r;
            }
            return encoder.draw(3);
        }
    );
    test::ReadbackPassRecorder readbackRecorder{
        recorder, resources, *commands, *reader
    };
    const auto r = graph.record(readbackRecorder, readbackDepthTextures);
    ASSERT_TRUE(r) << r.error().message();

    auto readback = NS::TransferPtr(
        context.device().newBuffer(256, MTL::ResourceStorageModeShared)
    );
    ASSERT_TRUE(readback);
    auto* blit = commands->blitCommandEncoder();
    blit->copyFromTexture(
        output.get(), 0, 0, MTL::Origin(0, 0, 0), MTL::Size(1, 1, 1),
        readback.get(), 0, 256, 256
    );
    blit->endEncoding();
    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
    const auto* samples = static_cast<const u8*>(readback->contents());
    EXPECT_NEAR(samples[2], expectedCenter * 255.0f, 1.0f);
    EXPECT_NEAR(samples[1], 0.75f * 255.0f, 1.0f);
    EXPECT_EQ(samples[0], 255);
}

class StoredDepth : public ::testing::TestWithParam<bool> {};

TEST(MetalDepth, BindsAnIndexedDepthCubeAlongside2DTexturesAndASampler) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_INDEXED_DEPTH_CUBE_SHADER)) {
        GTEST_SKIP() << "Compile assets/shaders to test indexed depth cubes";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto shader = ShaderLoader::loadShaderDescription(
        STARLIGHT_INDEXED_DEPTH_CUBE_SHADER
    );
    ASSERT_TRUE(shader) << shader.error().message();
    const auto handle = resources.createShader(*shader);
    ASSERT_TRUE(handle) << handle.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::bgra8unorm},
        .shader = *handle,
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle) << triangle.error().message();

    constexpr u8 imageRed = 192;
    const TextureUploadData colorData{
        .width = 1, .height = 1, .pixels = {imageRed, 0, 0, 255}
    };
    const auto image = resources.createTexture(colorData);
    ASSERT_TRUE(image) << image.error().message();
    // Leave slot 1 occupied so both depth texture indices differ from the
    // sampler.
    ASSERT_TRUE(resources.createTexture(colorData));
    ASSERT_TRUE(resources.createSampler({.filter = TextureFilter::linear}));
    const auto sampler = resources.createSampler({
        .filter = TextureFilter::nearest,
        .addressMode = TextureAddressMode::clampToEdge,
    });
    ASSERT_TRUE(sampler) << sampler.error().message();
    ASSERT_EQ(image->id, 0u);
    ASSERT_EQ(sampler->id, 1u);

    constexpr FrameDepthId flatDepth{0};
    constexpr FrameDepthId cubeDepth{1};
    constexpr std::array depthTextures{
        DepthTextureDescription{.width = 8, .height = 8},
        DepthTextureDescription{
            .width = 8, .height = 8, .shape = TextureShape::cube
        },
    };
    constexpr std::array faces{
        CubeFace::positiveX, CubeFace::negativeX, CubeFace::positiveY,
        CubeFace::negativeY, CubeFace::positiveZ, CubeFace::negativeZ,
    };
    constexpr f32 flatClear = 0.25f;
    constexpr f32 positiveZClear = 0.625f;
    const auto clear =
        [](RenderPassEncoder&,
           std::span<const FrameTextureBinding>) -> Result<void> { return {}; };
    sl::test::PassSequence graph;
    const PassDepth flatOutput{
        .target = Depth2D{flatDepth}, .clearDepth = flatClear
    };
    graph.addRenderPass({.depthAttachment = flatOutput}, clear);
    for (const auto face : faces) {
        const PassDepth output{
            .target = CubeFaceDepth{cubeDepth, face},
            .clearDepth = face == CubeFace::positiveZ ? positiveZClear : 1.0f,
        };
        graph.addRenderPass({.depthAttachment = output}, clear);
    }

    const auto draw = ShaderParameterBlock::fromValue(
        "draw", Vec4u{image->id, sampler->id, 0, 0}
    );
    const auto recordReadback =
        [&](RenderPassEncoder& encoder,
            std::span<const FrameTextureBinding> bindings) -> Result<void> {
        if (bindings.size() != 2) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Expected a 2D and a cube depth binding"
            );
        }
        const auto& flat = bindings[0];
        const auto& cube = bindings[1];
        EXPECT_EQ(flat.texture.id, 2u);
        EXPECT_EQ(cube.texture.id, 3u);
        const std::array blocks{
            draw, textureParameter(flat), textureParameter(cube)
        };
        return drawVertices(
            encoder, {.pipeline = *pipeline, .vertices = *triangle}, blocks,
            {.textures = {*image, flat.texture, cube.texture},
             .samplers = {*sampler}}
        );
    };
    const FramePassDescription readPass{
        .colorAttachments = {{.target = SurfaceHandle{0}}},
        .frameDepthReads = {
            {flatDepth, "flatDepthIndex"},
            {cubeDepth, "cubeDepthIndex", TextureShape::cube},
        },
    };
    graph.addRenderPass(readPass, recordReadback);

    auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, 1, 1, false
    );
    outputDescription->setStorageMode(MTL::StorageModeShared);
    outputDescription->setUsage(MTL::TextureUsageRenderTarget);
    auto output =
        NS::TransferPtr(context.device().newTexture(outputDescription));
    ASSERT_TRUE(output);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setTexture(output.get());
    color->setStoreAction(MTL::StoreActionStore);

    auto* commands = context.commandQueue().commandBuffer();
    MetalFrameTextures depthCache{resources};
    MetalRenderPassRecorder recorder{resources, commands, depthCache};
    test::ReadbackPassRecorder readback{recorder, resources, *commands, *pass};
    const auto r = graph.record(readback, depthTextures);
    ASSERT_TRUE(r) << r.error().message();
    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted)
        << parseMetalError(commands->error());

    std::array<u8, 4> pixel;
    output->getBytes(pixel.data(), pixel.size(), MTL::Region(0, 0, 1, 1), 0);
    EXPECT_EQ(pixel[0], imageRed);
    EXPECT_NEAR(pixel[1], flatClear * 255.0f, 1.0f);
    EXPECT_NEAR(pixel[2], positiveZClear * 255.0f, 1.0f);
    EXPECT_EQ(pixel[3], 255);
}

struct ShadowProbe {
    Vec3f offset;
    bool visible;
};

struct PointShadowFixture {
    std::vector<Vec3f> casters;
    std::vector<ShadowProbe> probes;
};

PointShadowFixture makePointShadowFixture(f32 range) {
    struct CubeAxes {
        Vec3f forward;
        Vec3f right;
        Vec3f down;
    };
    constexpr std::array axes{
        CubeAxes{{1, 0, 0}, {0, 0, -1}, {0, -1, 0}},
        CubeAxes{{-1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
        CubeAxes{{0, 1, 0}, {1, 0, 0}, {0, 0, 1}},
        CubeAxes{{0, -1, 0}, {1, 0, 0}, {0, 0, -1}},
        CubeAxes{{0, 0, 1}, {1, 0, 0}, {0, -1, 0}},
        CubeAxes{{0, 0, -1}, {-1, 0, 0}, {0, -1, 0}},
    };
    const auto world = [](Vec3f direction) {
        return direction * Vec3f{1.0f, 1.0f, -1.0f};
    };

    PointShadowFixture fixture;
    for (const auto& face : axes) {
        const auto ray = [&](f32 s, f32 t) {
            return world(face.forward + s * face.right + t * face.down);
        };
        fixture.casters.append_range(
            std::array{
                2.0f * ray(-0.8f, 0.1f),
                2.0f * ray(-0.2f, 0.1f),
                2.0f * ray(-0.5f, 0.75f),
            }
        );
        const auto mark = ray(-0.5f, 0.35f);
        fixture.probes.push_back({mark, true});
        fixture.probes.push_back({3.0f * mark, false});
        fixture.probes.push_back({3.0f * ray(0.5f, 0.35f), true});
    }

    // This triangle crosses the +X/+Z cube edge. Neither ray hits the tie.
    fixture.casters.append_range(
        std::array{
            world({2.6f, -0.8f, 1.4f}),
            world({1.4f, -0.8f, 2.6f}),
            world({2.0f, 0.8f, 2.0f}),
        }
    );
    fixture.probes.push_back({world({3.0f, 0.0f, 2.85f}), false});
    fixture.probes.push_back({world({2.85f, 0.0f, 3.0f}), false});

    const auto oblique = world({1.0f, -0.35f, 0.5f});
    fixture.probes.push_back({2.03f * oblique, true});
    fixture.probes.push_back({2.048f * oblique, false});
    // Dominant depth is inside the far plane while radial distance is outside.
    fixture.probes.push_back({(range - 0.25f) * oblique, true});

    fixture.casters.append_range(
        std::array{
            Vec3f{2.0f, -0.2f, -0.25f},
            Vec3f{2.0f, 0.2f, -0.25f},
            Vec3f{2.0f, 0.0f, 0.25f},
        }
    );
    fixture.probes.push_back({Vec3f{0.0f}, true});
    fixture.probes.push_back({{0.25f, 0.0f, 0.0f}, true});
    fixture.probes.push_back({{range - 0.25f, 0.0f, 0.0f}, false});
    fixture.probes.push_back({{range, 0.0f, 0.0f}, true});
    return fixture;
}

TEST(MetalDepth, ComparesPointShadowDepthAcrossFacesAndEdges) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    const kc::FileSystem files;
    if (not files.isFile(STARLIGHT_SHADOW_CASTER_SHADER) ||
        not files.isFile(STARLIGHT_POINT_SHADOW_VISIBILITY_SHADER)) {
        GTEST_SKIP()
            << "Compile assets/shaders to test point shadow visibility";
    }

    const PointLight light{.position = {5.0f, -3.0f, 9.0f}, .range = 6.0f};
    constexpr f32 nearPlane = 0.5f;
    const auto faces = PointShadowProjection::make(light, nearPlane);
    ASSERT_TRUE(faces) << faces.error().message();
    const auto fixture = makePointShadowFixture(light.range);

    struct ProbeVertex {
        Vec2f position;
        Vec3f worldProbe;
    };
    const u32 width = u32(fixture.probes.size());
    std::vector<ProbeVertex> vertices;
    for (u32 i = 0; i < width; ++i) {
        const f32 left = -1.0f + 2.0f * f32(i) / f32(width);
        const f32 right = -1.0f + 2.0f * f32(i + 1) / f32(width);
        const auto worldProbe = light.position + fixture.probes[i].offset;
        vertices.append_range(
            std::array{
                ProbeVertex{{left, -1.0f}, worldProbe},
                ProbeVertex{{right, -1.0f}, worldProbe},
                ProbeVertex{{left, 3.0f}, worldProbe},
            }
        );
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto upload = [&](const auto& values) {
        const auto source = std::as_bytes(std::span(values));
        Bytes bytes(source.size());
        std::memcpy(bytes.data(), source.data(), source.size());
        return resources.createBuffer(
            {.usage = DeviceBufferUsage::vertexBuffer,
             .bytes = std::move(bytes)}
        );
    };
    const auto casterVertices = upload(fixture.casters);
    const auto probeVertices = upload(vertices);
    ASSERT_TRUE(casterVertices) << casterVertices.error().message();
    ASSERT_TRUE(probeVertices) << probeVertices.error().message();
    const auto sampler = resources.createSampler({
        .filter = TextureFilter::nearest,
        .addressMode = TextureAddressMode::clampToEdge,
    });
    ASSERT_TRUE(sampler) << sampler.error().message();

    const auto casterDescription =
        ShaderLoader::loadShaderDescription(STARLIGHT_SHADOW_CASTER_SHADER);
    const auto probeDescription = ShaderLoader::loadShaderDescription(
        STARLIGHT_POINT_SHADOW_VISIBILITY_SHADER
    );
    ASSERT_TRUE(casterDescription) << casterDescription.error().message();
    ASSERT_TRUE(probeDescription) << probeDescription.error().message();
    const auto caster = resources.createShader(*casterDescription);
    const auto probe = resources.createShader(*probeDescription);
    ASSERT_TRUE(caster) << caster.error().message();
    ASSERT_TRUE(probe) << probe.error().message();
    const auto casterPipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.depth = DepthFormat::depth32float},
        .shader = *caster,
        .vertexLayout =
            {.stride = sizeof(Vec3f),
             .attributes = {{0, ValueType::f32_3x1, 0}}},
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
    });
    const auto probePipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::bgra8unorm},
        .shader = *probe,
        .vertexLayout = {
            .stride = sizeof(ProbeVertex),
            .attributes = {
                {0, ValueType::f32_2x1, offsetof(ProbeVertex, position)},
                {1, ValueType::f32_3x1, offsetof(ProbeVertex, worldProbe)}
            },
        },
    });
    ASSERT_TRUE(casterPipeline) << casterPipeline.error().message();
    ASSERT_TRUE(probePipeline) << probePipeline.error().message();
    const VertexDraw casterDraw{
        *casterPipeline, *casterVertices, u32(fixture.casters.size())
    };
    const VertexDraw probeDraw{
        *probePipeline, *probeVertices, u32(vertices.size())
    };

    const auto transform = ShaderParameterBlock::fromValue(
        "transform",
        TransformParameters{
            .modelToWorld = glm::translate(Mat4f{1.0f}, light.position)
        }
    );
    const auto pointLight =
        ForwardPointLightParameters::fromLights(std::span{&light, 1});
    ASSERT_TRUE(pointLight) << pointLight.error().message();
    const auto lightBlock = ShaderParameterBlock::fromValue(
        Str{ForwardPointLightParameters::blockName}, *pointLight
    );
    const auto pointShadow = ShaderParameterBlock::fromValue(
        Str{PointShadowParameters::blockName}, PointShadowParameters{
                                                   .nearPlane = nearPlane,
                                                   .receiverBias = 0.05f,
                                                   .samplerIndex = sampler->id
                                               }
    );
    constexpr std::array textures{DepthTextureDescription{
        .width = 64, .height = 64, .shape = TextureShape::cube
    }};
    const FrameDepthRead read{{0}, "pointShadowDepths", TextureShape::cube};

    auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, width, 1, false
    );
    outputDescription->setStorageMode(MTL::StorageModeShared);
    outputDescription->setUsage(MTL::TextureUsageRenderTarget);
    auto output =
        NS::TransferPtr(context.device().newTexture(outputDescription));
    ASSERT_TRUE(output);
    auto* outputPass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = outputPass->colorAttachments()->object(0);
    color->setTexture(output.get());
    color->setStoreAction(MTL::StoreActionStore);

    for (const bool withShadow : {false, true}) {
        SCOPED_TRACE(withShadow);
        sl::test::PassSequence graph;
        if (withShadow) {
            for (const auto& face : *faces) {
                const auto view = ShaderParameterBlock::fromValue(
                    "shadowView", face.worldToClip
                );
                graph.addRenderPass(
                    {.depthAttachment =
                         PassDepth{
                             .target = CubeFaceDepth{read.id, face.face}
                         }},
                    [&, view](
                        RenderPassEncoder& encoder,
                        std::span<const FrameTextureBinding>
                    ) {
                        const std::array blocks{transform, view};
                        return drawVertices(encoder, casterDraw, blocks);
                    }
                );
            }
        }

        FramePassDescription receiver{
            .colorAttachments = {{.target = SurfaceHandle{0}}}
        };
        if (withShadow) {
            receiver.frameDepthReads.push_back(read);
        }
        graph.addRenderPass(
            std::move(receiver),
            [&](RenderPassEncoder& encoder,
                std::span<const FrameTextureBinding> bindings) {
                std::array<
                    FrameDepthTextureIndex,
                    ForwardPointLightParameters::capacity>
                    maps{};
                if (not bindings.empty()) {
                    maps[0] = {bindings.front().texture.id, 1};
                }
                const auto depth =
                    ShaderParameterBlock::fromValue(read.parameterName, maps);
                const std::array blocks{lightBlock, pointShadow, depth};
                if (bindings.empty()) {
                    return drawVertices(encoder, probeDraw, blocks);
                }
                return drawVertices(
                    encoder, probeDraw, blocks,
                    {.textures = {bindings.front().texture},
                     .samplers = {*sampler}}
                );
            }
        );

        auto* commands = context.commandQueue().commandBuffer();
        MetalFrameTextures depthCache{resources};
        MetalRenderPassRecorder recorder{resources, commands, depthCache};
        test::ReadbackPassRecorder readback{
            recorder, resources, *commands, *outputPass
        };
        const auto r = graph.record(readback, textures);
        ASSERT_TRUE(r) << r.error().message();
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted)
            << parseMetalError(commands->error());

        std::vector<u8> pixels(width * rgba8BytesPerPixel);
        output->getBytes(
            pixels.data(), pixels.size(), MTL::Region(0, 0, width, 1), 0
        );
        for (u32 i = 0; i < width; ++i) {
            const bool visible = not withShadow || fixture.probes[i].visible;
            EXPECT_EQ(pixels[i * rgba8BytesPerPixel], visible ? 255 : 0)
                << "Probe " << i;
            EXPECT_EQ(pixels[i * rgba8BytesPerPixel + 3], 255) << "Probe " << i;
        }
    }
}

TEST(MetalAttachments, MatchesTheActualPassFormatsBeforeBinding) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available) {
        GTEST_SKIP() << "A Metal device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_TRIANGLE_SHADER)) {
        GTEST_SKIP()
            << "Compile assets/shaders/triangle.slang to create pipelines";
    }
    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto shader =
        ShaderLoader::loadShaderDescription(STARLIGHT_TRIANGLE_SHADER);
    ASSERT_TRUE(shader) << shader.error().message();
    const auto handle = resources.createShader(*shader);
    ASSERT_TRUE(handle) << handle.error().message();
    GraphicsPipelineDescription description{
        .attachmentFormats = {.color = TextureFormat::bgra8unorm},
        .shader = *handle,
        .vertexLayout = {
            .stride = 8, .attributes = {{0, ValueType::f32_2x1, 0}}
        },
    };
    const auto colorOnly = resources.createGraphicsPipeline(description);
    ASSERT_TRUE(colorOnly) << colorOnly.error().message();
    description.depth.writeEnabled = true;
    EXPECT_FALSE(resources.createGraphicsPipeline(description));
    description.attachmentFormats.depth = DepthFormat::depth32float;
    const auto withDepth = resources.createGraphicsPipeline(description);
    ASSERT_TRUE(withDepth) << withDepth.error().message();

    const auto makeColor = [&](MTL::PixelFormat format) {
        auto* texture =
            MTL::TextureDescriptor::texture2DDescriptor(format, 1, 1, false);
        texture->setUsage(MTL::TextureUsageRenderTarget);
        return NS::TransferPtr(context.device().newTexture(texture));
    };
    const auto bgra = makeColor(MTL::PixelFormatBGRA8Unorm);
    const auto rgba = makeColor(MTL::PixelFormatRGBA8Unorm);
    ASSERT_TRUE(bgra);
    ASSERT_TRUE(rgba);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setLoadAction(MTL::LoadActionClear);
    auto* commands = context.commandQueue().commandBuffer();

    color->setTexture(bgra.get());
    auto* native = commands->renderCommandEncoder(pass);
    ASSERT_NE(native, nullptr);
    {
        MetalRenderPassEncoder encoder{resources, native, *pass};
        const auto formats = encoder.attachmentFormats();
        ASSERT_TRUE(formats);
        EXPECT_EQ(formats->color, TextureFormat::bgra8unorm);
        EXPECT_FALSE(formats->depth);
        EXPECT_FALSE(encoder.setPipeline(*withDepth));
        EXPECT_TRUE(encoder.setPipeline(*colorOnly));
    }
    color->setTexture(rgba.get());
    native = commands->renderCommandEncoder(pass);
    ASSERT_NE(native, nullptr);
    {
        MetalRenderPassEncoder encoder{resources, native, *pass};
        const auto formats = encoder.attachmentFormats();
        ASSERT_TRUE(formats);
        EXPECT_EQ(formats->color, TextureFormat::rgba8unorm);
        EXPECT_FALSE(encoder.setPipeline(*colorOnly));
    }
    auto* second = pass->colorAttachments()->object(1);
    second->setTexture(bgra.get());
    second->setLoadAction(MTL::LoadActionClear);
    native = commands->renderCommandEncoder(pass);
    ASSERT_NE(native, nullptr);
    {
        MetalRenderPassEncoder encoder{resources, native, *pass};
        EXPECT_FALSE(encoder.attachmentFormats());
        const auto r = encoder.setPipeline(*colorOnly);
        ASSERT_FALSE(r);
        EXPECT_EQ(
            r.error().message(),
            "Pipelines support one color attachment at slot zero"
        );
    }
    commands->commit();
    commands->waitUntilCompleted();
    EXPECT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
}

TEST(MetalAttachments, EncodesLinearClearAndFragmentRgbForSrgbTargets) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    if (not NS::TransferPtr(MTL::CreateSystemDefaultDevice())) {
        GTEST_SKIP() << "A Metal device is required";
    }
    MetalContext context;
    MetalResourcePool resources{{}, context};
    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct VertexInput { float2 position [[attribute(0)]]; };
        vertex float4 vertexMain(VertexInput input [[stage_in]]) {
            return float4(input.position, 0, 1);
        }
        fragment float4 fragmentMain() { return float4(0, 0.5, 0, 0.5); }
    )";
    NS::Error* error = nullptr;
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), nullptr, &error
    ));
    ASSERT_TRUE(library) << parseMetalError(error);
    auto shader = MetalShader::create(
        library,
        {
            .entryPoints =
                {{ShaderStage::vertex, "vertexMain"},
                 {ShaderStage::fragment, "fragmentMain"}},
            .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
        }
    );
    ASSERT_TRUE(shader) << shader.error().message();
    const auto handle = resources.registerShader(std::move(*shader));
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle);

    struct OutputCase {
        MTL::PixelFormat nativeFormat;
        TextureFormat engineFormat;
        int encodedMidtone;
    };
    const std::array cases{
        OutputCase{MTL::PixelFormatBGRA8Unorm, TextureFormat::bgra8unorm, 128},
        OutputCase{
            MTL::PixelFormatBGRA8Unorm_sRGB, TextureFormat::bgra8unormSrgb, 188
        },
    };
    for (const auto& output : cases) {
        SCOPED_TRACE(output.encodedMidtone);
        auto* description = MTL::TextureDescriptor::texture2DDescriptor(
            output.nativeFormat, 2, 1, false
        );
        description->setStorageMode(MTL::StorageModeShared);
        description->setUsage(MTL::TextureUsageRenderTarget);
        auto texture =
            NS::TransferPtr(context.device().newTexture(description));
        ASSERT_TRUE(texture);
        auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
        auto* color = pass->colorAttachments()->object(0);
        color->setTexture(texture.get());
        color->setLoadAction(MTL::LoadActionClear);
        color->setStoreAction(MTL::StoreActionStore);
        color->setClearColor(MTL::ClearColor{0.5, 0, 0, 0.5});

        auto* commands = context.commandQueue().commandBuffer();
        auto* native = commands->renderCommandEncoder(pass);
        ASSERT_NE(native, nullptr);
        {
            MetalRenderPassEncoder encoder{resources, native, *pass};
            const auto formats = encoder.attachmentFormats();
            ASSERT_TRUE(formats) << formats.error().message();
            EXPECT_EQ(formats->color, output.engineFormat);
            const auto pipeline = resources.createGraphicsPipeline({
                .attachmentFormats = *formats,
                .shader = handle,
                .vertexLayout = test::fullscreenTriangleLayout(),
            });
            ASSERT_TRUE(pipeline) << pipeline.error().message();
            // Leave the first pixel at its clear value and draw to the second.
            native->setScissorRect(MTL::ScissorRect{1, 0, 1, 1});
            const auto r = drawVertices(
                encoder, {.pipeline = *pipeline, .vertices = *triangle}, {}
            );
            ASSERT_TRUE(r) << r.error().message();
        }
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

        std::array<Byte, 2 * rgba8BytesPerPixel> pixels;
        texture->getBytes(
            pixels.data(), pixels.size(), MTL::Region(0, 0, 2, 1), 0
        );
        EXPECT_EQ(pixels[1], 0);
        EXPECT_NEAR(pixels[2], output.encodedMidtone, 1);
        EXPECT_EQ(pixels[3], 128);
        EXPECT_NEAR(pixels[5], output.encodedMidtone, 1);
        EXPECT_EQ(pixels[6], 0);
        EXPECT_EQ(pixels[7], 128);
    }
}

TEST_P(StoredDepth, SamplesDepthInALaterPass) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto image = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 0, 0, 255}}
    );
    ASSERT_TRUE(image);
    ASSERT_EQ(image->id, 0u);
    EXPECT_FALSE(resources.createDepthTexture({.width = 0, .height = 8}));
    EXPECT_FALSE(resources.createDepthTexture(
        {.width = 8, .height = maxTextureDimension2D + 1}
    ));
    const auto depth = resources.createDepthTexture({.width = 8, .height = 8});
    ASSERT_TRUE(depth);
    ASSERT_EQ(depth->id, 1u);
    const ShaderResourceDependencies dependencies{.textures = {*image, *depth}};

    const bool drawTriangle = GetParam();
    GraphicsPipelineHandle depthPipeline, colorPipeline;
    DeviceBufferHandle vertices;
    if (drawTriangle) {
        if (not kc::FileSystem{}.isFile(STARLIGHT_TRIANGLE_SHADER)) {
            GTEST_SKIP() << "Compile assets/shaders/triangle.slang to exercise "
                            "pipeline creation";
        }
        const auto shader =
            ShaderLoader::loadShaderDescription(STARLIGHT_TRIANGLE_SHADER);
        ASSERT_TRUE(shader) << shader.error().message();
        const auto handle = resources.createShader(*shader);
        ASSERT_TRUE(handle) << handle.error().message();
        const auto buffer = resources.createBuffer(
            {.usage = DeviceBufferUsage::vertexBuffer,
             .bytes = Bytes(3 * sizeof(Vec2f))}
        );
        ASSERT_TRUE(buffer);
        vertices = *buffer;
        GraphicsPipelineDescription pipeline{
            .attachmentFormats = {.depth = DepthFormat::depth32float},
            .shader = *handle,
            .vertexLayout =
                {.stride = 8, .attributes = {{0, ValueType::f32_2x1, 0}}},
            .depth = {.compare = DepthCompare::less, .writeEnabled = true}
        };
        auto created = resources.createGraphicsPipeline(pipeline);
        ASSERT_TRUE(created) << created.error().message();
        depthPipeline = *created;
        pipeline.attachmentFormats.color = TextureFormat::bgra8unorm;
        created = resources.createGraphicsPipeline(pipeline);
        ASSERT_TRUE(created) << created.error().message();
        colorPipeline = *created;
    }

    auto* commands = context.commandQueue().commandBuffer();
    MetalFrameTextures depthTextures{resources};
    MetalRenderPassRecorder recorder{resources, commands, depthTextures};
    RenderPassDescription pass{
        .depthAttachment = DepthAttachment{
            .target = DepthTexture2D{*depth},
            .clearDepth = 0.75f,
            .storeOp = StoreOp::store
        }
    };
    const auto record = [&](RenderPassEncoder& encoder,
                            bool checkFeedback) -> Result<void> {
        const auto formats = encoder.attachmentFormats();
        if (not formats) {
            return Error::unexpected(formats.error());
        }
        EXPECT_FALSE(formats->color);
        EXPECT_EQ(formats->depth, DepthFormat::depth32float);
        if (drawTriangle) {
            EXPECT_FALSE(encoder.setPipeline(colorPipeline));
            auto r = encoder.setPipeline(depthPipeline);
            if (not r) {
                return r;
            }
            if (checkFeedback) {
                EXPECT_FALSE(encoder.setShaderParameters({}, dependencies));
            }
            r = encoder.setShaderParameters({}, {});
            if (not r) {
                return r;
            }
            r = encoder.setVertexBuffer({.handle = vertices});
            if (not r) {
                return r;
            }
            return encoder.draw(3);
        }
        return {};
    };
    const auto recordImported = [&](RenderPassEncoder& encoder) {
        return record(encoder, true);
    };
    auto invalid = pass;
    invalid.depthAttachment->target = DepthTexture2D{*image};
    EXPECT_FALSE(recorder.renderPass(invalid, recordImported));
    ASSERT_TRUE(recorder.renderPass(pass, recordImported));
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.depthAttachment =
             PassDepth{
                 .target = Depth2D{readbackDepth},
                 .clearDepth = 0.75f,
             }},
        [&](RenderPassEncoder& encoder, std::span<const FrameTextureBinding>) {
            return record(encoder, false);
        }
    );
    expectStoredDepth(
        context, resources, commands, recorder, graph, *image,
        drawTriangle ? 0.0f : 0.75f
    );

    resources.destroyTexture(*depth);
    EXPECT_FALSE(resources.validateResources(dependencies));
    auto replacement = resources.createDepthTexture({.width = 8, .height = 8});
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->id, depth->id);
    auto* nextCommands = context.commandQueue().commandBuffer();
    MetalRenderPassRecorder next{resources, nextCommands, depthTextures};
    EXPECT_FALSE(next.renderPass(pass, recordImported));
}

INSTANTIATE_TEST_SUITE_P(
    MetalDepth, StoredDepth, ::testing::Bool(),
    [](const ::testing::TestParamInfo<bool>& info) {
        return info.param ? "Draw" : "Clear";
    }
);

struct ShadowReceiverCase {
    const char* name;
    bool usesMetallicRoughness{true};
    f32 metallic{0.0f};
    int lit{0};
    int shadowed{0};
    // Point contribution at the upper left, upper right, and lower left probes.
    std::array<int, 3> pointContribution{};
    std::vector<PointLight> pointLights;
    bool comparePointShadows{false};
    bool opposingDirectional{false};
    bool hdr{false};
    Vec3f receiverEmission{0.0f};
    bool reflections{false};
    bool probeEdge{false};
    bool filtered{false};
    bool cascades{false};
    Vec3f sunColor{1.0f};
};

std::ostream& operator<<(
    std::ostream& stream, const ShadowReceiverCase& sample
) {
    return stream << sample.name;
}

class ShadowReceivers : public ::testing::TestWithParam<ShadowReceiverCase> {};

TEST_P(ShadowReceivers, ForwardShadowsFollowMovingCasters) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    const auto& sample = GetParam();
    const bool usesMetallicRoughness = sample.usesMetallicRoughness;
    const std::array shaderFiles{
        STARLIGHT_SHADOW_CASTER_SHADER,
        usesMetallicRoughness ? STARLIGHT_METALLIC_ROUGHNESS_SHADER
                              : STARLIGHT_SIMPLE_SHADER,
        STARLIGHT_UNLIT_SHADER,
        usesMetallicRoughness ? STARLIGHT_METALLIC_ROUGHNESS_SHADOWED_SHADER
                              : STARLIGHT_SHADOWED_SHADER,
    };
    const kc::FileSystem files;
    for (const auto* file : shaderFiles) {
        if (not files.isFile(file)) {
            GTEST_SKIP()
                << "Compile assets/shaders to test the forward shadow path";
        }
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    std::array<ShaderHandle, shaderFiles.size()> shaders;
    for (u64 i = 0; i < shaderFiles.size(); ++i) {
        const auto description =
            ShaderLoader::loadShaderDescription(shaderFiles[i]);
        ASSERT_TRUE(description) << description.error().message();
        const auto shader = resources.createShader(*description);
        ASSERT_TRUE(shader) << shader.error().message();
        shaders[i] = *shader;
    }
    const auto& [caster, lit, unlit, shadowedLit] = shaders;
    constexpr PrimitiveHandle casterPrimitive{0, 1};
    constexpr PrimitiveHandle receiverPrimitive{1, 1};
    constexpr PrimitiveHandle compositePrimitive{2, 1};
    ToneMappingSettings toneMapping{.fullscreenTriangle = compositePrimitive};
    DeviceBufferHandle fullscreenVertices;
    if (sample.hdr) {
        if (not files.isFile(STARLIGHT_TONE_MAPPING_SHADER)) {
            GTEST_SKIP() << "Compile the tone-mapping shader";
        }
        const auto description =
            ShaderLoader::loadShaderDescription(STARLIGHT_TONE_MAPPING_SHADER);
        ASSERT_TRUE(description) << description.error().message();
        const auto shader = resources.createShader(*description);
        ASSERT_TRUE(shader) << shader.error().message();
        toneMapping.shader = *shader;
        const auto triangle = test::uploadFullscreenTriangle(resources);
        ASSERT_TRUE(triangle) << triangle.error().message();
        fullscreenVertices = *triangle;
    }

    const Vec3f lightDirection{0.0f, -0.8f, 0.6f};
    const auto normal = glm::normalize(lightDirection + Vec3f{0, 0, 1});
    std::array casterTriangle{
        Vertex3{{-0.3f, -0.32f, 0.75f}, normal, {}},
        Vertex3{{0.3f, -0.32f, 0.75f}, normal, {}},
        Vertex3{{0.0f, 0.32f, 0.75f}, normal, {}},
    };
    std::array receiverTriangle{
        Vertex3{{-1.0f, -1.0f, 0.4f}, normal, {}},
        Vertex3{{3.0f, -1.0f, 0.4f}, normal, {}},
        Vertex3{{-1.0f, 3.0f, 0.4f}, normal, {}},
    };
    if (sample.probeEdge || sample.cascades) {
        // A thin upright triangle meets the sloped floor at y = 0.
        casterTriangle = {
            Vertex3{{-0.25f, 0, 0.4f}, normal, {}},
            Vertex3{{0.25f, 0, 0.4f}, normal, {}},
            Vertex3{{0, 0, 0.85f}, normal, {}},
        };
        receiverTriangle = {
            Vertex3{{-1, -1, 0.3f}, normal, {}},
            Vertex3{{3, -1, 0.3f}, normal, {}},
            Vertex3{{-1, 3, 0.7f}, normal, {}},
        };
    }
    const auto upload = [&](const auto& triangle) {
        Bytes bytes(sizeof(triangle));
        std::memcpy(bytes.data(), triangle.data(), bytes.size());
        return resources.createBuffer(
            {.usage = DeviceBufferUsage::vertexBuffer,
             .bytes = std::move(bytes)}
        );
    };
    const auto casterVertices = upload(casterTriangle);
    const auto receiverVertices = upload(receiverTriangle);
    const auto white = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 255, 255, 255}}
    );
    const auto sampler = resources.createSampler({});
    ASSERT_TRUE(casterVertices);
    ASSERT_TRUE(receiverVertices);
    ASSERT_TRUE(white);
    ASSERT_TRUE(sampler);

    Opt<SpecularEnvironment> environment;
    if (sample.reflections) {
        // Constant 0.125 radiance in all RGB channels (binary16).
        TextureUploadData cube{
            .width = 1,
            .height = 1,
            .format = TextureFormat::rgba16float,
            .shape = TextureShape::cube,
        };
        for (u32 face = 0; face < cubeFaceCount; ++face) {
            cube.pixels.insert(
                cube.pixels.end(), {0, 0x30, 0, 0x30, 0, 0x30, 0, 0x3c}
            );
        }
        const auto texture = resources.createTexture(cube);
        ASSERT_TRUE(texture);
        environment =
            SpecularEnvironment{.texture = *texture, .sampler = *sampler};
    }

    constexpr u32 size = 32;
    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        sample.hdr ? MTL::PixelFormatBGRA8Unorm_sRGB
                   : MTL::PixelFormatBGRA8Unorm,
        size, size, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    auto target = NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(target);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setTexture(target.get());
    color->setLoadAction(MTL::LoadActionClear);
    color->setStoreAction(MTL::StoreActionStore);

    if (not sample.hdr) {
        const auto cameraDepth =
            resources.createDepthTexture({.width = size, .height = size});
        ASSERT_TRUE(cameraDepth) << cameraDepth.error().message();
        auto* depth = pass->depthAttachment();
        depth->setTexture(resources.getTexture(*cameraDepth));
        depth->setClearDepth(1.0);
        depth->setLoadAction(MTL::LoadActionClear);
        depth->setStoreAction(MTL::StoreActionDontCare);
    }

    ForwardShadowSettings settings{
        .rigidDepth = caster,
        .shaders =
            {
                {lit, {.supportsRigidDepth = true, .receiver = shadowedLit}},
                {unlit, {.supportsRigidDepth = true}},
            },
        .coverage = {.shadowDistance = 0.7f, .casterReach = 0.3f},
        .resolution = sample.probeEdge ? size / 2 : size,
        .filterDirectionalShadows = sample.filtered,
    };
    if (sample.cascades) {
        settings.directionalCascadeSplits = Vec2f{0.15f, 0.4f};
        settings.coverage.shadowDistance = 4.1f;
        settings.resolution = 56;
    }
    if (sample.comparePointShadows) {
        const auto shadowSampler = resources.createSampler({
            .filter = TextureFilter::nearest,
            .addressMode = TextureAddressMode::clampToEdge,
        });
        ASSERT_TRUE(shadowSampler) << shadowSampler.error().message();
        settings.point = ForwardPointShadowSettings{
            .sampler = *shadowSampler,
            .resolution = 128,
        };
    }
    ForwardRenderPathBuilder builder;
    builder.enableShadows(settings);
    if (sample.hdr) {
        builder.useToneMapping(toneMapping);
    }
    const auto path = builder.build();
    ASSERT_TRUE(path) << path.error().message();
    const RenderPath::ShaderLookup lookupShader =
        [&](ShaderHandle handle) -> const ShaderDescription* {
        const auto* shader = resources.getShader(handle);
        return shader ? &shader->description() : nullptr;
    };
    const Mat4f identity{1.0f};
    CameraMatrices camera{
        .worldToView = glm::translate(identity, Vec3f{0.0f, 0.0f, -1.0f}),
        .viewToClip = glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 2.0f),
    };
    const auto light =
        std::make_shared<const DirectionalLight>(DirectionalLight{
            .directionTo = lightDirection,
            .intensity = 0.75f,
            .color = sample.sunColor
        });
    const ShaderResourceDependencies materialResources{
        .textures = {*white}, .samplers = {*sampler}
    };
    const auto makeItem = [&](PrimitiveHandle primitive, ShaderHandle shader,
                              const Mat4f& transform,
                              Vec4f baseColor = Vec4f{1.0f}) {
        DrawGroup item{
            .primitives = {{.primitive = primitive}},
            .shader = shader,
            .parameters =
                {
                    ShaderParameterBlock::fromValue(
                        "transform",
                        TransformParameters{.modelToWorld = transform}
                    ),
                    ShaderParameterBlock::fromValue("baseColor", baseColor),
                    ShaderParameterBlock::fromValue(
                        "draw", Vec4u{white->id, sampler->id, 0, 0}
                    ),
                },
            .sampledResources = materialResources,
        };
        if (usesMetallicRoughness && shader == lit) {
            item.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    "surfaceMaps", SurfaceMapParameters{.hasEmissive = 1}
                )
            );
            for (const auto* name : {"normalMap", "metallicRoughnessMap"}) {
                item.parameters.push_back(
                    ShaderParameterBlock::fromValue(name, Vec4u{})
                );
            }
            item.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    "emissiveMap", Vec4u{white->id, sampler->id, 0, 0}
                )
            );
            item.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{MetallicRoughnessParameters::blockName},
                    MetallicRoughnessParameters{
                        .perceptualRoughness = 0.65f,
                        .metallic = sample.metallic,
                        .emissiveRadiance = primitive == receiverPrimitive
                                                ? sample.receiverEmission
                                                : Vec3f{0.0f},
                    }
                )
            );
        }
        return item;
    };

    MetalFrameTextures depthTextures{resources};
    std::array<u8, 3> ordinaryPointPixels{};
    u8 ordinaryGreen{};
    // The orthographic view keeps each pixel on the same world point as the
    // eye moves back. Probe both ends and the midpoint of each transition.
    struct Transition {
        f32 start;
        f32 midpoint;
        f32 end;
    };
    constexpr Transition nearBlend{0.64f, 0.67f, 0.70f};
    constexpr Transition farBlend{1.60f, 1.65f, 1.70f};
    constexpr Transition fade{3.86f, 3.98f, 4.10f};
    constexpr std::array depths{
        nearBlend.start,   nearBlend.midpoint,
        nearBlend.end,     farBlend.start,
        farBlend.midpoint, farBlend.end,
        fade.start,        fade.midpoint,
        fade.end,          4.2f,
    };
    constexpr u32 probeRow = 12;
    constexpr u32 edgeColumn = 5;
    constexpr auto receiverY = 1.0f - 2.0f * (probeRow + 0.5f) / size;
    constexpr auto receiverZ = 0.4f + 0.1f * receiverY;
    int edgeStart{};
    int edgeMidpoint{};
    const auto frameCount = sample.cascades ? depths.size() : 2u;
    for (std::size_t frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
        const bool secondFrame = frameIndex == 1;
        if (sample.cascades) {
            const auto eyeZ = receiverZ + depths[frameIndex];
            camera.worldToView = glm::translate(identity, Vec3f{0, 0, -eyeZ});
            camera.viewToClip =
                glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 5.0f);
        }

        const bool moveCaster = secondFrame && not sample.comparePointShadows &&
                                not sample.cascades;
        const f32 casterX = moveCaster ? 0.47f : -0.47f;
        const bool pointShadows = secondFrame && sample.comparePointShadows;
        auto pointLights = sample.pointLights;
        Config::Renderer limits;
        std::vector<DirectionalLightRef> directions{light};
        if (sample.opposingDirectional) {
            directions.push_back(
                std::make_shared<const DirectionalLight>(DirectionalLight{
                    .directionTo = {0, 0.8f, 0.6f}, .intensity = 0.25f
                })
            );
            limits.maxDirectionalShadowLights = secondFrame ? 2 : 1;
        }
        if (sample.comparePointShadows && not pointShadows) {
            limits.maxPointShadowLights = 0;
        }
        // The angled light moves the shadow above the caster in the camera
        // view.
        const auto transform = glm::translate(identity, Vec3f{casterX, 0, 0});
        const bool litCaster = usesMetallicRoughness && not sample.hdr;
        const auto casterShader = litCaster ? lit : unlit;
        const auto casterColor = sample.hdr ? Vec4f{0, 1, 0, 1} : Vec4f{1.0f};
        auto casterItem =
            makeItem(casterPrimitive, casterShader, transform, casterColor);
        casterItem.castsShadows = true;
        std::vector<DrawGroup> items{
            makeItem(receiverPrimitive, lit, identity), std::move(casterItem)
        };
        // Only the filtered path compensates for depth variation across
        // the floor at this deliberately coarse map resolution.
        items.front().castsShadows = sample.filtered;
        if (sample.hdr) {
            // Draw the far receiver second so the foreground needs depth.
            std::swap(items.front(), items.back());
        }
        const auto frame = (*path)->prepare(
            {
                .scene =
                    {
                        .drawGroups = std::move(items),
                        .directionalLights = std::move(directions),
                        .pointLights = std::move(pointLights),
                        .specularEnvironment = environment,
                    },
                .views =
                    {{.target = SurfaceHandle{0},
                      .camera = camera,
                      .drawableSize = {size, size}}},
                .resources = materialResources,
            },
            {.lookupShader = lookupShader, .limits = ForwardLightLimits{limits}}
        );
        ASSERT_TRUE(frame) << frame.error().message();
        ASSERT_EQ(
            frame->passes.size(),
            2u + (sample.cascades ? 2u : 0u) +
                (sample.opposingDirectional && secondFrame) +
                (pointShadows ? 6u * sample.pointLights.size() : 0u) +
                sample.hdr
        );

        sl::test::PassSequence graph;
        for (const auto& passPlan : frame->passes) {
            ASSERT_EQ(passPlan.drawLists.size(), 1);
            graph.addRenderPass(
                passPlan.description,
                [&, passPlan](
                    RenderPassEncoder& encoder,
                    std::span<const FrameTextureBinding> bindings
                ) -> Result<void> {
                    const auto formats = encoder.attachmentFormats();
                    if (not formats) {
                        return Error::unexpected(formats.error());
                    }
                    const auto& list = passPlan.drawLists.front();
                    for (const auto& item : list.draws->groups) {
                        const auto primitive =
                            item.primitives.front().primitive;
                        const bool composite = primitive == compositePrimitive;
                        const auto pipeline = resources.createGraphicsPipeline({
                            .attachmentFormats = *formats,
                            .shader = item.shader,
                            .vertexLayout =
                                composite ? test::fullscreenTriangleLayout()
                                          : Vertex3::layout(),
                            .depth = list.depth,
                        });
                        if (not pipeline) {
                            return Error::unexpected(pipeline.error());
                        }

                        const auto& shader =
                            resources.getShader(item.shader)->description();
                        const auto vertices =
                            composite ? fullscreenVertices
                                      : (primitive == casterPrimitive
                                             ? *casterVertices
                                             : *receiverVertices);
                        if (const auto r = encoder.setPipeline(*pipeline);
                            not r) {
                            return r;
                        }
                        const auto vertexBuffer =
                            encoder.setVertexBuffer({.handle = vertices});
                        if (not vertexBuffer) {
                            return vertexBuffer;
                        }
                        const DrawParameters::PassInputs inputs{
                            .parameters = passPlan.parameters,
                            .textures = bindings,
                        };
                        const auto bound =
                            DrawParameters::bind(encoder, shader, item, inputs);
                        if (not bound) {
                            return bound;
                        }
                        if (const auto r = encoder.draw(3); not r) {
                            return r;
                        }
                    }
                    return {};
                }
            );
        }

        auto* commands = context.commandQueue().commandBuffer();
        MetalRenderPassRecorder recorder{resources, commands, depthTextures};
        test::ReadbackPassRecorder readback{
            recorder, resources, *commands, *pass
        };
        const auto r =
            graph.record(readback, frame->depthTextures, frame->colorTextures);
        ASSERT_TRUE(r) << r.error().message();
        depthTextures.finishRecording();
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

        constexpr u32 channels = 4;
        std::array<u8, size * size * channels> pixels;
        target->getBytes(
            pixels.data(), size * channels, MTL::Region(0, 0, size, size), 0
        );
        const auto intensity = [&](u32 x, u32 y) {
            return pixels[(y * size + x) * channels];
        };
        if (sample.cascades) {
            const auto depth = depths[frameIndex];
            SCOPED_TRACE(depth);
            EXPECT_NEAR(intensity(24, probeRow), sample.lit, 2);
            const auto center = intensity(8, probeRow);
            if (depth <= fade.start) {
                EXPECT_NEAR(center, sample.shadowed, 3);
            } else if (depth == fade.midpoint) {
                EXPECT_NEAR(center, (sample.lit + sample.shadowed) / 2, 3);
            } else {
                EXPECT_NEAR(center, sample.lit, 2);
            }

            if (depth == nearBlend.start) {
                EXPECT_LT(intensity(8, 15), (sample.lit + sample.shadowed) / 2);
            }

            // Adjacent maps disagree at the silhouette. The midpoint must
            // blend the two endpoint readbacks equally.
            const int edge = intensity(edgeColumn, probeRow);
            if (depth == nearBlend.start || depth == farBlend.start) {
                edgeStart = edge;
            } else if (
                depth == nearBlend.midpoint || depth == farBlend.midpoint
            ) {
                edgeMidpoint = edge;
            } else if (depth == nearBlend.end || depth == farBlend.end) {
                EXPECT_GT(std::abs(edgeStart - edge), 4);
                EXPECT_NEAR(edgeMidpoint, 0.5f * (edgeStart + edge), 2);
            }
            continue;
        }
        if (sample.probeEdge) {
            const u32 column = secondFrame ? 23 : 8;
            EXPECT_NEAR(intensity(0, 15), sample.lit, 1);
            EXPECT_NEAR(intensity(31, 15), sample.lit, 1);
            EXPECT_NEAR(intensity(31 - column, 12), sample.lit, 1);
            EXPECT_LT(
                intensity(column, 15), (sample.lit + sample.shadowed) / 2
            );
            EXPECT_NEAR(intensity(column, 13), sample.shadowed, 2);

            // The caster spans four map texels at its base. Eight screen
            // pixels to either side clears even the outermost filter tap.
            EXPECT_NEAR(intensity(column - 8, 12), sample.lit, 1);
            EXPECT_NEAR(intensity(column + 8, 12), sample.lit, 1);
            EXPECT_NEAR(intensity(column, 0), sample.lit, 1);
            int partial = 0;
            for (u32 x = column - 7; x <= column + 7; ++x) {
                const auto value = intensity(x, 12);
                if (value > sample.shadowed + 1 && value < sample.lit - 1) {
                    ++partial;
                }
            }
            if (sample.filtered) {
                EXPECT_GE(partial, 2);
            } else {
                EXPECT_EQ(partial, 0);
            }
            continue;
        }
        if (sample.hdr) {
            const u32 casterColumn = casterX < 0.0f ? 8 : 23;
            const auto casterPixel = (16 * size + casterColumn) * channels;
            // PBR Neutral desaturates linear green at unit intensity.
            EXPECT_NEAR(pixels[casterPixel], 34, 2);
            EXPECT_NEAR(pixels[casterPixel + 1], 241, 2);
            EXPECT_NEAR(pixels[casterPixel + 2], 34, 2);
        }
        if (sample.comparePointShadows) {
            const u8 topRed = pixels[(8 * size + 8) * channels + 2];
            const u8 bottomRed = pixels[(23 * size + 8) * channels + 2];
            const u8 bottomBlue = intensity(8, 23);
            if (sample.pointLights.size() == 2) {
                // Opposite light positions cast shadows on opposite rows.
                const u8 green = pixels[(8 * size + 8) * channels + 1];
                if (pointShadows) {
                    EXPECT_GT(ordinaryGreen, green);
                    EXPECT_LE(green, 1);
                    EXPECT_GT(
                        pixels[(23 * size + 8) * channels + 1], bottomBlue
                    );
                } else {
                    ordinaryGreen = green;
                }
            }
            EXPECT_LE(intensity(8, 8), 1);
            EXPECT_GT(topRed, 0);
            EXPECT_GT(bottomBlue, 0);
            if (pointShadows) {
                EXPECT_NEAR(topRed, ordinaryPointPixels[0], 1);
                EXPECT_NEAR(bottomRed, bottomBlue, 1);
                EXPECT_LT(bottomRed, ordinaryPointPixels[1]);
                EXPECT_NEAR(bottomBlue, ordinaryPointPixels[2], 1);
            } else {
                EXPECT_GT(bottomRed, bottomBlue);
                ordinaryPointPixels = {topRed, bottomRed, bottomBlue};
            }
            continue;
        }
        if (sample.opposingDirectional) {
            // The weaker light adds 11 linear levels. It always lights the
            // upper shadow, but can shadow the lower row only on frame two.
            const u32 column = secondFrame ? 23 : 8;
            EXPECT_NEAR(intensity(column, 8), 75, 1);
            EXPECT_NEAR(intensity(column, 23), secondFrame ? 235 : 246, 1);
            EXPECT_NEAR(intensity(31 - column, 8), 246, 1);
            continue;
        }
        const bool casterOnLeft = casterX < 0.0f;
        const auto left = casterOnLeft ? sample.shadowed : sample.lit;
        const auto right = casterOnLeft ? sample.lit : sample.shadowed;
        EXPECT_NEAR(intensity(8, 8), left + sample.pointContribution[0], 1);
        EXPECT_NEAR(intensity(23, 8), right + sample.pointContribution[1], 1);
        // A second row detects vertically mirrored depth sampling.
        EXPECT_NEAR(
            intensity(8, 23), sample.lit + sample.pointContribution[2], 1
        );
    }
}

INSTANTIATE_TEST_SUITE_P(
    MetalShadow, ShadowReceivers,
    ::testing::Values(
        ShadowReceiverCase{
            .name = "CascadedDiffuse",
            .usesMetallicRoughness = false,
            .lit = 235,
            .shadowed = 64,
            .filtered = true,
            .cascades = true
        },
        ShadowReceiverCase{
            .name = "CascadedDielectric",
            .lit = 56,
            .filtered = true,
            .cascades = true
        },
        ShadowReceiverCase{
            .name = "LegacyDiffuse",
            .usesMetallicRoughness = false,
            .lit = 235,
            .shadowed = 64
        },
        ShadowReceiverCase{
            .name = "OpposingDirectionalShadows",
            .usesMetallicRoughness = false,
            .opposingDirectional = true
        },
        ShadowReceiverCase{
            .name = "HardEdge",
            .usesMetallicRoughness = false,
            .lit = 235,
            .shadowed = 64,
            .probeEdge = true
        },
        ShadowReceiverCase{
            .name = "FilteredEdge",
            .usesMetallicRoughness = false,
            .lit = 235,
            .shadowed = 64,
            .probeEdge = true,
            .filtered = true
        },
        ShadowReceiverCase{
            .name = "FilteredDielectric",
            .lit = 56,
            .probeEdge = true,
            .filtered = true
        },
        ShadowReceiverCase{.name = "Dielectric", .lit = 56},
        ShadowReceiverCase{
            .name = "TintedDielectric", .lit = 28, .sunColor = {1, 0.75f, 0.5f}
        },
        ShadowReceiverCase{.name = "Metal", .metallic = 1.0f, .lit = 93},
        ShadowReceiverCase{
            .name = "ReflectiveMetal",
            .metallic = 1.0f,
            .lit = 113,
            .shadowed = 20,
            .reflections = true
        },
        ShadowReceiverCase{
            .name = "MetalWithPointLight",
            .metallic = 1.0f,
            .lit = 93,
            .pointContribution = {15, 15, 6},
            .pointLights =
                {{.position = {0, 0.46875f, 2.4f},
                  .intensity = 2.0f,
                  .range = 12.0f}},
        },
        ShadowReceiverCase{
            .name = "PointLightLeft",
            .metallic = 1.0f,
            .lit = 93,
            .pointContribution = {29, 7, 4},
            .pointLights =
                {{.position = {-0.75f, 0.46875f, 1.4f}, .range = 12.0f}},
        },
        ShadowReceiverCase{
            .name = "SpotLightLeft",
            .metallic = 1.0f,
            .lit = 93,
            .pointContribution = {29, 0, 0},
            .pointLights =
                {{.position = {-0.75f, 0.46875f, 1.4f},
                  .range = 12.0f,
                  .cone =
                      SpotCone{
                          .directionFrom = {0, 0, -1},
                          .innerAngleDegrees = 15,
                          .outerAngleDegrees = 30,
                      }}},
        },
        ShadowReceiverCase{
            .name = "PointLightRight",
            .metallic = 1.0f,
            .lit = 93,
            .pointContribution = {7, 29, 2},
            .pointLights =
                {{.position = {0.75f, 0.46875f, 1.4f}, .range = 12.0f}},
        },
        ShadowReceiverCase{
            .name = "PointAndDirectionalShadows",
            .pointLights =
                {{.position = {-0.46875f, 0.85f, 1.4f},
                  .color = {1.0f, 0.0f, 0.0f},
                  .intensity = 4.0f,
                  .range = 6.0f}},
            .comparePointShadows = true,
        },
        ShadowReceiverCase{
            .name = "OpposingPointShadows",
            .pointLights =
                {{.position = {-0.46875f, 0.85f, 1.4f},
                  .color = {1, 0, 0},
                  .intensity = 4,
                  .range = 6},
                 {.position = {-0.46875f, -0.85f, 1.4f},
                  .color = {0, 1, 0},
                  .intensity = 4,
                  .range = 6}},
            .comparePointShadows = true,
        },
        ShadowReceiverCase{.name = "HdrDielectric", .lit = 118, .hdr = true},
        ShadowReceiverCase{
            .name = "HdrEmissiveReceiver",
            // Blue bytes after tone mapping and sRGB encoding.
            .lit = 151,
            .shadowed = 128,
            .hdr = true,
            .receiverEmission = {2.0f, 0.5f, 0.25f},
        },
        ShadowReceiverCase{
            .name = "HdrPointAndDirectionalShadows",
            .pointLights =
                {{.position = {-0.46875f, 0.85f, 1.4f},
                  .color = {1.0f, 0.0f, 0.0f},
                  .intensity = 4.0f,
                  .range = 6.0f}},
            .comparePointShadows = true,
            .hdr = true,
        }
    ),
    [](const ::testing::TestParamInfo<ShadowReceiverCase>& info) {
        return info.param.name;
    }
);

}  // namespace
