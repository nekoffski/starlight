#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>

#include "MetalReadbackRecorder.hh"
#include "MetalTestPipeline.hh"
#include "PassSequence.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/renderer/frontend/FrameTextureParameters.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"

namespace {
using namespace sl;

constexpr FrameColorId sceneColor{0};
constexpr ColorTextureDescription hdrTarget{.width = 4, .height = 2};

Result<GraphicsPipelineHandle> createHdrProducer(
    MetalContext& context, MetalResourcePool& resources
) {
    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct VertexInput { float2 position [[attribute(0)]]; };

        vertex float4 fullscreen(VertexInput input [[stage_in]]) {
            return float4(input.position, 0, 1);
        }

        fragment float4 writeHdr(float4 position [[position]]) {
            const float3 patches[8] = {
                float3(0), float3(0.5), float3(2), float3(4),
                float3(3, 0.5, 0.125), float3(0, 0.75, 0.125),
                float3(as_type<float>(0x7f800000u), 0.125, as_type<float>(0xff800000u)),
                float3(as_type<float>(0x7fc00000u), 0.25, -2)
            };
            const uint2 texel(uint(position.x), uint(position.y));
            return float4(patches[min(texel.y, 1u) * 4 + texel.x], 0);
        }
    )";
    NS::Error* error = nullptr;
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), nullptr, &error
    ));
    if (not library) {
        return Error::unexpected(
            ErrorCode::metalError, "Could not compile HDR test producer: {}",
            parseMetalError(error)
        );
    }
    const ShaderDescription producer{
        .entryPoints =
            {{ShaderStage::vertex, "fullscreen"},
             {ShaderStage::fragment, "writeHdr"}},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
    };
    auto shader = MetalShader::create(library, producer);
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    return resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::rgba16float},
        .shader = resources.registerShader(std::move(*shader)),
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
}

struct TestTriangle {
    DeviceBufferHandle vertices;
    DeviceBufferHandle indices;
};

Result<TestTriangle> uploadIndexedFullscreenTriangle(
    MetalResourcePool& resources
) {
    const auto vertices = test::uploadFullscreenTriangle(resources);
    if (not vertices) {
        return Error::unexpected(vertices.error());
    }
    const std::array<u32, 3> indices{0, 1, 2};
    Bytes indexBytes(sizeof(indices));
    std::memcpy(indexBytes.data(), indices.data(), indexBytes.size());
    const auto indexBuffer = resources.createBuffer(
        {.usage = DeviceBufferUsage::indexBuffer,
         .bytes = std::move(indexBytes)}
    );
    if (not indexBuffer) {
        return Error::unexpected(indexBuffer.error());
    }
    return TestTriangle{*vertices, *indexBuffer};
}

Result<void> drawTriangle(
    RenderPassEncoder& encoder, GraphicsPipelineHandle pipeline,
    TestTriangle triangle, std::span<const ShaderParameterBlock> parameters,
    const ShaderResourceDependencies& dependencies = {}
) {
    if (const auto r = encoder.setPipeline(pipeline); not r) {
        return r;
    }
    if (const auto r = encoder.setVertexBuffer({.handle = triangle.vertices});
        not r) {
        return r;
    }
    if (const auto r = encoder.setIndexBuffer({.handle = triangle.indices});
        not r) {
        return r;
    }
    if (const auto r = encoder.setShaderParameters(parameters, dependencies);
        not r) {
        return r;
    }
    return encoder.drawIndexed({.indexCount = 3});
}

using Rgb = std::array<int, 3>;
using PatchValues = std::array<Rgb, hdrTarget.width * hdrTarget.height>;

struct ReadbackCase {
    TextureFormat format;
    MTL::PixelFormat nativeFormat;
    f32 exposure;
    PatchValues expected;
};

TEST(MetalToneMapping, MapsHdrPatchesToLinearAndSrgbTargets) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_TONE_MAPPING_SHADER)) {
        GTEST_SKIP() << "Compile the tone-mapping shader";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    // Reserve index zero so sampling proves the graph supplied the real index.
    const auto reserved =
        resources.createDepthTexture({.width = 1, .height = 1});
    ASSERT_TRUE(reserved) << reserved.error().message();
    const auto producer = createHdrProducer(context, resources);
    ASSERT_TRUE(producer) << producer.error().message();
    const auto shader =
        ShaderLoader::loadShaderDescription(STARLIGHT_TONE_MAPPING_SHADER);
    ASSERT_TRUE(shader) << shader.error().message();
    const auto consumer = resources.createShader(*shader);
    ASSERT_TRUE(consumer) << consumer.error().message();
    const auto triangle = uploadIndexedFullscreenTriangle(resources);
    ASSERT_TRUE(triangle) << triangle.error().message();

    // Rounded RGB from the Khronos equations, in source patch order.
    const std::array cases{
        ReadbackCase{
            TextureFormat::bgra8unorm,
            MTL::PixelFormatBGRA8Unorm,
            1.0f,
            {{{0, 0, 0},
              {117, 117, 117},
              {245, 245, 245},
              {251, 251, 251},
              {249, 87, 63},
              {0, 191, 32},
              {255, 255, 255},
              {0, 64, 0}}}
        },
        ReadbackCase{
            TextureFormat::bgra8unormSrgb,
            MTL::PixelFormatBGRA8Unorm_sRGB,
            1.0f,
            {{{0, 0, 0},
              {181, 181, 181},
              {250, 250, 250},
              {253, 253, 253},
              {252, 158, 136},
              {0, 225, 99},
              {255, 255, 255},
              {0, 137, 0}}}
        },
        ReadbackCase{
            TextureFormat::bgra8unormSrgb,
            MTL::PixelFormatBGRA8Unorm_sRGB,
            0.5f,
            {{{0, 0, 0},
              {126, 126, 126},
              {240, 240, 240},
              {250, 250, 250},
              {248, 122, 81},
              {0, 165, 71},
              {255, 255, 255},
              {0, 99, 0}}}
        },
    };
    MetalFrameTextures textures{resources};
    for (const auto& testCase : cases) {
        SCOPED_TRACE(testCase.nativeFormat);
        SCOPED_TRACE(testCase.exposure);
        FramePlan frame{.colorTextures = {hdrTarget}};
        const ToneMapping::Inputs inputs{
            .destination = {0},
            .sceneColor = sceneColor,
            .bloomColor = sceneColor
        };
        const auto appended = ToneMapping::append(
            frame, inputs,
            {.shader = *consumer,
             .fullscreenTriangle = {0},
             .exposure = testCase.exposure}
        );
        ASSERT_TRUE(appended) << appended.error().message();
        const auto& composite = frame.passes.at(0);
        const auto& description = composite.description;
        ASSERT_EQ(description.frameColorReads.size(), 2);
        for (const auto& read : description.frameColorReads) {
            const auto indexBlock = std::ranges::find(
                shader->uniforms, read.parameterName, &ShaderUniform::name
            );
            ASSERT_NE(indexBlock, shader->uniforms.end());
            EXPECT_EQ(indexBlock->size, sizeof(Vec4u));
        }
        ASSERT_EQ(shader->resourceTables.size(), 1);
        ASSERT_EQ(shader->resourceTables.front().arrays.size(), 1);
        const auto& array = shader->resourceTables.front().arrays.front();
        EXPECT_EQ(array.kind, ShaderResourceKind::colorTexture);
        EXPECT_EQ(array.count, resourceTableCapacity);

        ASSERT_EQ(composite.batches.size(), 1);
        const auto& batch = composite.batches.front();
        const auto& item = frame.items.at(batch.firstItem);
        const auto pipeline = resources.createGraphicsPipeline({
            .attachmentFormats = {.color = testCase.format},
            .shader = item.shader,
            .vertexLayout = test::fullscreenTriangleLayout(),
            .depth = batch.depth,
        });
        ASSERT_TRUE(pipeline) << pipeline.error().message();
        auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
            testCase.nativeFormat, hdrTarget.width, hdrTarget.height, false
        );
        outputDescription->setUsage(MTL::TextureUsageRenderTarget);
        outputDescription->setStorageMode(MTL::StorageModeShared);
        const auto target =
            NS::TransferPtr(context.device().newTexture(outputDescription));
        ASSERT_TRUE(target);
        auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
        auto* attachment = pass->colorAttachments()->object(0);
        attachment->setTexture(target.get());
        attachment->setLoadAction(MTL::LoadActionDontCare);
        attachment->setStoreAction(MTL::StoreActionStore);

        sl::test::PassSequence graph;
        graph.addRenderPass(
            {.colorAttachments =
                 {{.target = sceneColor, .loadOp = LoadOp::clear}}},
            [&](
                RenderPassEncoder& encoder, std::span<const FrameTextureBinding>
            ) { return drawTriangle(encoder, *producer, *triangle, {}); }
        );
        graph.addRenderPass(
            description,
            [&](RenderPassEncoder& encoder,
                std::span<const FrameTextureBinding> bindings) -> Result<void> {
                if (bindings.size() != 2 ||
                    bindings.front().texture != bindings.back().texture) {
                    return Error::unexpected(
                        ErrorCode::renderEncodingFailed,
                        "Expected both tone-mapping inputs to bind HDR scene "
                        "color"
                    );
                }
                auto blocks = item.parameters;
                for (const auto& binding : bindings) {
                    blocks.push_back(textureParameter(binding));
                }
                return drawTriangle(
                    encoder, *pipeline, *triangle, blocks,
                    {.textures = {bindings.front().texture}}
                );
            }
        );
        auto* commands = context.commandQueue().commandBuffer();
        ASSERT_NE(commands, nullptr);
        MetalRenderPassRecorder recorder{resources, commands, textures};
        test::ReadbackPassRecorder readback{
            recorder, resources, *commands, *pass
        };
        const auto r = graph.record(readback, {}, frame.colorTextures);
        ASSERT_TRUE(r) << r.error().message();
        textures.finishRecording();
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

        std::array<u8, hdrTarget.width * hdrTarget.height * 4> bytes{};
        target->getBytes(
            bytes.data(), hdrTarget.width * 4,
            MTL::Region(0, 0, hdrTarget.width, hdrTarget.height), 0
        );
        for (u64 pixel = 0; pixel < testCase.expected.size(); ++pixel) {
            SCOPED_TRACE(pixel);
            for (u64 channel = 0; channel < 3; ++channel) {
                EXPECT_NEAR(
                    bytes[pixel * 4 + (2 - channel)],
                    testCase.expected[pixel][channel], 1
                );
            }
            EXPECT_EQ(bytes[pixel * 4 + 3], 255);
        }
    }
}

TEST(MetalToneMapping, UpsamplesAndAddsBloomBeforeExposure) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_TONE_MAPPING_SHADER)) {
        GTEST_SKIP() << "Compile the tone-mapping shader";
    }
    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto producer = createHdrProducer(context, resources);
    ASSERT_TRUE(producer) << producer.error().message();
    const auto triangle = uploadIndexedFullscreenTriangle(resources);
    ASSERT_TRUE(triangle) << triangle.error().message();
    const auto shader =
        ShaderLoader::loadShaderDescription(STARLIGHT_TONE_MAPPING_SHADER);
    ASSERT_TRUE(shader) << shader.error().message();
    const auto composite = resources.createShader(*shader);
    ASSERT_TRUE(composite) << composite.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::bgra8unorm},
        .shader = *composite,
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
    ASSERT_TRUE(pipeline) << pipeline.error().message();

    constexpr ColorTextureDescription oddScene{.width = 4, .height = 3};
    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, oddScene.width, oddScene.height, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    const auto output =
        NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(output);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    pass->colorAttachments()->object(0)->setTexture(output.get());
    pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionStore);

    struct Sample {
        f32 strength;
        f32 exposure;
        int nearHighlight;
        Rgb centerBlend;
    };
    // At (1, 0) the scene has 0.5 and reconstruction yields 0.125 bloom.
    // At (1, 1) it also interpolates between differently tinted bloom rows.
    constexpr std::array samples{
        Sample{0.0f, 1.0f, 117, {0, 191, 32}},
        Sample{0.5f, 1.0f, 133, {135, 214, 37}},
        Sample{0.5f, 0.5f, 62, {66, 107, 14}},
    };
    constexpr FrameColorId bloomColor{1};
    constexpr ColorTextureDescription bloomTarget{.width = 2, .height = 2};
    const auto writeHdr = [&](RenderPassEncoder& encoder,
                              std::span<const FrameTextureBinding>) {
        return drawTriangle(encoder, *producer, *triangle, {});
    };
    MetalFrameTextures textures{resources};
    for (const auto& sample : samples) {
        SCOPED_TRACE(sample.exposure);
        SCOPED_TRACE(sample.strength);
        FramePlan frame{.colorTextures = {oddScene, bloomTarget}};
        const ToneMapping::Inputs inputs{
            .destination = {0},
            .sceneColor = sceneColor,
            .bloomColor = bloomColor,
            .bloomStrength = sample.strength,
        };
        const ToneMappingSettings settings{
            .shader = *composite,
            .fullscreenTriangle = {0},
            .exposure = sample.exposure,
        };
        const auto appended = ToneMapping::append(frame, inputs, settings);
        ASSERT_TRUE(appended) << appended.error().message();
        const auto& toneMapping = frame.passes.at(0);
        const auto& item = frame.items.at(toneMapping.batches.at(0).firstItem);
        sl::test::PassSequence graph;
        graph.addRenderPass(
            {.colorAttachments =
                 {{.target = sceneColor, .loadOp = LoadOp::clear}}},
            writeHdr
        );
        graph.addRenderPass(
            {.colorAttachments =
                 {{.target = bloomColor, .loadOp = LoadOp::clear}}},
            writeHdr
        );
        graph.addRenderPass(
            toneMapping.description,
            [&](RenderPassEncoder& encoder,
                std::span<const FrameTextureBinding> bindings) -> Result<void> {
                auto blocks = item.parameters;
                ShaderResourceDependencies sampled;
                for (const auto& binding : bindings) {
                    blocks.push_back(textureParameter(binding));
                    sampled.textures.push_back(binding.texture);
                }
                return drawTriangle(
                    encoder, *pipeline, *triangle, blocks, sampled
                );
            }
        );

        auto* commands = context.commandQueue().commandBuffer();
        ASSERT_NE(commands, nullptr);
        MetalRenderPassRecorder recorder{resources, commands, textures};
        test::ReadbackPassRecorder readback{
            recorder, resources, *commands, *pass
        };
        const auto r = graph.record(readback, {}, frame.colorTextures);
        ASSERT_TRUE(r) << r.error().message();
        textures.finishRecording();
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

        constexpr u32 rowBytes = oddScene.width * rgba8BytesPerPixel;
        constexpr u32 tintedPixel = rowBytes + rgba8BytesPerPixel;
        std::array<u8, 2 * rowBytes> pixels{};
        output->getBytes(
            pixels.data(), rowBytes, MTL::Region(0, 0, oddScene.width, 2), 0
        );
        for (u32 channel = 0; channel < 3; ++channel) {
            EXPECT_EQ(pixels[channel], 0);
            EXPECT_NEAR(
                pixels[rgba8BytesPerPixel + channel], sample.nearHighlight, 1
            );
            EXPECT_NEAR(
                pixels[tintedPixel + (2 - channel)],
                sample.centerBlend[channel], 1
            );
        }
        if (sample.strength == 0.0f) {
            EXPECT_NEAR(pixels[2 * rgba8BytesPerPixel + 2], 245, 1);
            EXPECT_NEAR(pixels[3 * rgba8BytesPerPixel + 2], 251, 1);
        }
    }
}

}  // namespace
