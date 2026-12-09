#include <gtest/gtest.h>

#include <array>
#include <glm/gtc/packing.hpp>
#include <kcore/io/FileSystem.hh>
#include <limits>
#include <vector>

#include "MetalReadbackRecorder.hh"
#include "MetalTestPipeline.hh"
#include "PassSequence.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/renderer/frontend/FrameTextureParameters.hh"
#include "starlight/renderer/postprocess/Bloom.hh"

namespace {
using namespace sl;

struct FullscreenDraw {
    GraphicsPipelineHandle pipeline;
    DeviceBufferHandle vertices;
};

Result<void> draw(
    RenderPassEncoder& encoder, const FullscreenDraw& draw,
    std::span<const ShaderParameterBlock> parameters,
    const ShaderResourceDependencies& dependencies = {}
) {
    if (const auto r = encoder.setPipeline(draw.pipeline); not r) {
        return r;
    }
    if (const auto r = encoder.setVertexBuffer({.handle = draw.vertices});
        not r) {
        return r;
    }
    if (const auto r = encoder.setShaderParameters(parameters, dependencies);
        not r) {
        return r;
    }
    return encoder.draw(3);
}

Result<FullscreenDraw> makeHdrDraw(
    MetalResourcePool& resources, ShaderHandle shader,
    DeviceBufferHandle vertices
) {
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::rgba16float},
        .shader = shader,
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
    if (not pipeline) {
        return Error::unexpected(pipeline.error());
    }
    return FullscreenDraw{.pipeline = *pipeline, .vertices = vertices};
}

Result<void> drawFilteredColor(
    RenderPassEncoder& encoder, const FullscreenDraw& fullscreen,
    std::span<const FrameTextureBinding> bindings,
    std::span<const ShaderParameterBlock> itemParameters = {}
) {
    if (bindings.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Expected one bloom texture binding"
        );
    }
    const auto& binding = bindings.front();
    std::vector<ShaderParameterBlock> blocks(
        itemParameters.begin(), itemParameters.end()
    );
    blocks.push_back(textureParameter(binding));
    return draw(encoder, fullscreen, blocks, {.textures = {binding.texture}});
}

struct BloomProbe {
    Vec2u pixel;
    Vec3f rgb;
};

struct BloomSample {
    std::string_view name;
    Vec2u sourceSize;
    Vec2u reducedSize;
    Vec2u hotPixel;
    Vec4f radiance;
    std::vector<BloomProbe> probes;
};

struct BloomDraws {
    BloomFilterShaders shaders;
    FullscreenDraw source;
    FullscreenDraw extract;
    FullscreenDraw blur;
    FullscreenDraw read;
};

void checkBloom(
    MetalContext& context, MetalResourcePool& resources,
    const BloomDraws& draws, const BloomSample& sample
) {
    SCOPED_TRACE(sample.name);
    FramePlan frame{
        .colorTextures = {
            {.width = sample.sourceSize.x, .height = sample.sourceSize.y}
        },
    };
    const auto bloom = Bloom::append(
        frame,
        {.source = {0}, .fullscreenTriangle = {1, 1}, .shaders = draws.shaders}
    );
    ASSERT_TRUE(bloom) << bloom.error().message();

    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.colorAttachments =
             {{.target = FrameColorId{0}, .loadOp = LoadOp::clear}}},
        [&](RenderPassEncoder& encoder, std::span<const FrameTextureBinding>) {
            const std::array blocks{
                ShaderParameterBlock::fromValue(
                    "location", Vec4u{sample.hotPixel, 0, 0}
                ),
                ShaderParameterBlock::fromValue("radiance", sample.radiance),
            };
            return draw(encoder, draws.source, blocks);
        }
    );
    for (const auto& pass : frame.passes) {
        const auto output = std::get<FrameColorId>(
            pass.description.colorAttachments.at(0).target
        );
        const auto& texture = frame.colorTextures.at(output.value);
        EXPECT_EQ(texture.width, sample.reducedSize.x);
        EXPECT_EQ(texture.height, sample.reducedSize.y);
        const auto& item = frame.items.at(pass.batches.at(0).firstItem);
        graph.addRenderPass(
            pass.description, [&draws, &item](
                                  RenderPassEncoder& encoder,
                                  std::span<const FrameTextureBinding> bindings
                              ) {
                const auto& fullscreen = item.shader == draws.shaders.extract
                                             ? draws.extract
                                             : draws.blur;
                return drawFilteredColor(
                    encoder, fullscreen, bindings, item.parameters
                );
            }
        );
    }
    graph.addRenderPass(
        {
            .colorAttachments = {{.target = SurfaceHandle{0}}},
            .frameColorReads = {{*bloom, "bloomSource"}},
        },
        [&draws](
            RenderPassEncoder& encoder,
            std::span<const FrameTextureBinding> bindings
        ) { return drawFilteredColor(encoder, draws.read, bindings); }
    );

    const auto width = sample.reducedSize.x;
    const auto height = sample.reducedSize.y;
    auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA16Float, width, height, false
    );
    outputDescription->setUsage(MTL::TextureUsageRenderTarget);
    outputDescription->setStorageMode(MTL::StorageModeShared);
    const auto output =
        NS::TransferPtr(context.device().newTexture(outputDescription));
    ASSERT_TRUE(output);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    pass->colorAttachments()->object(0)->setTexture(output.get());
    pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionStore);

    auto* commands = context.commandQueue().commandBuffer();
    ASSERT_NE(commands, nullptr);
    MetalFrameTextures cache{resources};
    MetalRenderPassRecorder recorder{resources, commands, cache};
    test::ReadbackPassRecorder readback{recorder, resources, *commands, *pass};
    const auto r = graph.record(readback, {}, frame.colorTextures);
    ASSERT_TRUE(r) << r.error().message();
    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

    using Pixel = std::array<u16, 4>;
    std::vector<Pixel> pixels(width * height);
    output->getBytes(
        pixels.data(), width * sizeof(Pixel), MTL::Region(0, 0, width, height),
        0
    );
    for (const auto& probe : sample.probes) {
        SCOPED_TRACE(
            ::testing::Message() << probe.pixel.x << "," << probe.pixel.y
        );
        const auto& pixel = pixels[probe.pixel.y * width + probe.pixel.x];
        for (u32 channel = 0; channel < 3; ++channel) {
            EXPECT_NEAR(
                glm::unpackHalf1x16(pixel[channel]), probe.rgb[channel], 0.005f
            );
        }
    }
}

TEST(MetalBloom, FiltersBrightPixelsAndHandlesPartialFootprints) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto device = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not device || not device->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    const kc::FileSystem files;
    if (not files.isFile(STARLIGHT_BLOOM_EXTRACT_SHADER) ||
        not files.isFile(STARLIGHT_BLOOM_BLUR_SHADER)) {
        GTEST_SKIP() << "Compile the stock bloom shaders";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto vertices = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(vertices) << vertices.error().message();
    const auto extractDescription =
        ShaderLoader::loadShaderDescription(STARLIGHT_BLOOM_EXTRACT_SHADER);
    ASSERT_TRUE(extractDescription) << extractDescription.error().message();
    const auto blurDescription =
        ShaderLoader::loadShaderDescription(STARLIGHT_BLOOM_BLUR_SHADER);
    ASSERT_TRUE(blurDescription) << blurDescription.error().message();
    const auto extract = resources.createShader(*extractDescription);
    ASSERT_TRUE(extract) << extract.error().message();
    const auto blur = resources.createShader(*blurDescription);
    ASSERT_TRUE(blur) << blur.error().message();

    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct VertexInput { float2 position [[attribute(0)]]; };
        struct Resources { array<texture2d<float>, 64> textures; };

        vertex float4 fullscreen(VertexInput input [[stage_in]]) {
            return float4(input.position, 0, 1);
        }
        fragment float4 writeImpulse(float4 position [[position]],
            constant uint4& location [[buffer(0)]],
            constant float4& radiance [[buffer(1)]]) {
            return all(uint2(position.xy) == location.xy)
                ? radiance : float4(0.25, 0.25, 0.25, 1);
        }
        fragment float4 readBloom(float4 position [[position]],
            constant Resources& resources [[buffer(0)]],
            constant uint4& bloomSource [[buffer(1)]]) {
            return resources.textures[bloomSource.x].read(uint2(position.xy));
        }
    )";
    auto options = NS::TransferPtr(MTL::CompileOptions::alloc()->init());
    options->setLanguageVersion(MTL::LanguageVersion3_0);
    NS::Error* error = nullptr;
    const auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), options.get(),
        &error
    ));
    ASSERT_TRUE(library) << parseMetalError(error);
    const ShaderDescription producer{
        .entryPoints =
            {{ShaderStage::vertex, "fullscreen"},
             {ShaderStage::fragment, "writeImpulse"}},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
        .uniforms = {
            {0, sizeof(Vec4u), "location"}, {1, sizeof(Vec4f), "radiance"}
        },
    };
    auto consumer = producer;
    consumer.entryPoints.at(ShaderStage::fragment) = "readBloom";
    consumer.uniforms = {{1, sizeof(Vec4u), "bloomSource"}};
    consumer.resourceTables = {
        {"resources", 0, 512, {{ShaderResourceKind::colorTexture, 64, 0, 8, 0}}}
    };
    auto producerShader = MetalShader::create(library, producer);
    ASSERT_TRUE(producerShader) << producerShader.error().message();
    auto consumerShader = MetalShader::create(library, consumer);
    ASSERT_TRUE(consumerShader) << consumerShader.error().message();
    const auto sourceDraw = makeHdrDraw(
        resources, resources.registerShader(std::move(*producerShader)),
        *vertices
    );
    ASSERT_TRUE(sourceDraw) << sourceDraw.error().message();
    const auto readDraw = makeHdrDraw(
        resources, resources.registerShader(std::move(*consumerShader)),
        *vertices
    );
    ASSERT_TRUE(readDraw) << readDraw.error().message();
    const auto extractDraw = makeHdrDraw(resources, *extract, *vertices);
    ASSERT_TRUE(extractDraw) << extractDraw.error().message();
    const auto blurDraw = makeHdrDraw(resources, *blur, *vertices);
    ASSERT_TRUE(blurDraw) << blurDraw.error().message();
    const BloomDraws draws{
        .shaders = {*extract, *blur},
        .source = *sourceDraw,
        .extract = *extractDraw,
        .blur = *blurDraw,
        .read = *readDraw,
    };

    // Peak 9 leaves 8 after the threshold. Only the valid texels share it.
    const Vec4f bright{9.0f, 4.5f, 2.25f, 1.0f};
    const Vec3f extracted{8.0f, 4.0f, 2.0f};
    constexpr f32 center = 70.0f / 256.0f;
    constexpr f32 neighbor = 56.0f / 256.0f;
    constexpr f32 clampedEdge = 163.0f / 256.0f;
    constexpr f32 farEdge = 9.0f / 256.0f;
    const auto adjacent = extracted * (center * neighbor / 4.0f);
    const std::array samples{
        BloomSample{
            "dark",
            {5, 3},
            {3, 2},
            {0, 0},
            Vec4f{0.25f},
            {{{0, 0}, Vec3f{0.0f}}, {{2, 1}, Vec3f{0.0f}}}
        },
        BloomSample{
            "center",
            {21, 21},
            {11, 11},
            {10, 10},
            bright,
            {{{5, 5}, extracted * (center * center / 4.0f)},
             {{4, 5}, adjacent},
             {{6, 5}, adjacent},
             {{5, 4}, adjacent},
             {{5, 6}, adjacent},
             {{0, 5}, Vec3f{0.0f}}}
        },
        BloomSample{
            "odd corner",
            {7, 5},
            {4, 3},
            {6, 4},
            bright,
            {{{3, 2}, extracted * (clampedEdge * clampedEdge)},
             {{0, 0}, extracted * (farEdge * (37.0f / 256.0f))}}
        },
        BloomSample{
            "one-pixel axis",
            {1, 7},
            {1, 4},
            {0, 6},
            bright,
            {{{0, 3}, extracted * clampedEdge}, {{0, 0}, extracted * farEdge}}
        },
        BloomSample{
            "invalid channels",
            {1, 1},
            {1, 1},
            {0, 0},
            {9.0f, -1.0f, std::numeric_limits<f32>::quiet_NaN(), 1.0f},
            {{{0, 0}, {8.0f, 0.0f, 0.0f}}}
        },
        BloomSample{
            "soft knee",
            {1, 1},
            {1, 1},
            {0, 0},
            {1.0f, 0.5f, 0.0f, 1.0f},
            {{{0, 0}, {0.0625f, 0.03125f, 0.0f}}}
        },
    };
    for (const auto& sample : samples) {
        checkBloom(context, resources, draws, sample);
    }
}

}  // namespace
