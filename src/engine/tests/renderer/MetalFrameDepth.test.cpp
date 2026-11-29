#include <gtest/gtest.h>

#include <array>

#include "MetalTestPipeline.hh"
#include "starlight/platform/metal/MetalDevice.hh"

namespace {
using namespace sl;

class MetalFrameDepth : public ::testing::Test {
    void SetUp() override {
        auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        if (not available ||
            not available->supportsFamily(MTL::GPUFamilyMetal3)) {
            GTEST_SKIP() << "A Metal 3 device is required";
        }
    }

    NS::SharedPtr<NS::AutoreleasePool> m_pool{
        NS::TransferPtr(NS::AutoreleasePool::alloc()->init())
    };
};

constexpr DepthTextureDescription smallDepth{.width = 8, .height = 8};
constexpr DepthTextureDescription wideDepth{.width = 16, .height = 8};
constexpr DepthTextureDescription cubeDepth{
    .width = smallDepth.width,
    .height = smallDepth.height,
    .shape = TextureShape::cube,
};

Result<TextureHandle> recordDepthFrame(
    RenderDevice& device, const DepthTextureDescription& description
) {
    TextureHandle depth;
    const auto r = device.trySubmitFrame([&](auto& recorder) -> Result<void> {
        const auto texture = recorder.acquireSampledDepthTexture(description);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        depth = *texture;
        DepthAttachment attachment{
            .target = DepthTexture2D{depth}, .storeOp = StoreOp::store
        };
        if (description.shape == TextureShape::cube) {
            attachment.target = DepthCubeFace{depth, CubeFace::positiveX};
        }
        return recorder.renderPass(
            {.depthAttachment = attachment},
            [](RenderPassEncoder&) -> Result<void> { return {}; }
        );
    });
    if (not r) {
        return Error::unexpected(r.error());
    }
    return depth;
}

TEST_F(MetalFrameDepth, IsolatesFrameSlotsAndReusesDepthAfterCompletion) {
    Config config;
    config.renderer.maxFramesInFlight = 2;
    config.renderer.maxTextures = 2;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);

    for (const auto& description : {smallDepth, cubeDepth}) {
        const auto first = recordDepthFrame(*device, description);
        ASSERT_TRUE(first) << first.error().message();
        const auto second = recordDepthFrame(*device, description);
        ASSERT_TRUE(second) << second.error().message();
        EXPECT_NE(*first, *second);

        device->waitIdle();
        const auto reused = recordDepthFrame(*device, description);
        ASSERT_TRUE(reused) << reused.error().message();
        EXPECT_EQ(*reused, *first);
        device->waitIdle();
    }
}

TEST_F(MetalFrameDepth, ReplacesAnUnusedDescriptionWithinTheSharedTableLimit) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 1;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);

    const auto first = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(first) << first.error().message();
    device->waitIdle();

    auto previous = *first;
    for (const auto& description : {cubeDepth, smallDepth, wideDepth}) {
        const auto replacement = recordDepthFrame(*device, description);
        ASSERT_TRUE(replacement) << replacement.error().message();
        EXPECT_EQ(replacement->id, previous.id);
        EXPECT_NE(*replacement, previous);
        EXPECT_FALSE(device->validateResources({.textures = {previous}}));
        previous = *replacement;
        device->waitIdle();
    }
}

TEST_F(MetalFrameDepth, RejectsDepthTargetsWithIncompatibleShapes) {
    MetalContext context;
    MetalResourcePool resources{{}, context};
    MetalFrameDepthTextures cache{resources};
    auto* commands = context.commandQueue().commandBuffer();
    MetalRenderPassRecorder recorder{resources, commands, cache};
    const auto cube = recorder.acquireSampledDepthTexture(cubeDepth);
    const auto flat = recorder.acquireSampledDepthTexture(smallDepth);
    ASSERT_TRUE(cube) << cube.error().message();
    ASSERT_TRUE(flat) << flat.error().message();

    const std::array<DepthTarget, 3> invalidTargets{
        DepthTexture2D{*cube},
        DepthCubeFace{*flat, CubeFace::positiveX},
        DepthCubeFace{*cube, static_cast<CubeFace>(6)},
    };
    for (const auto& target : invalidTargets) {
        const auto r = recorder.renderPass(
            {.depthAttachment = DepthAttachment{.target = target}},
            [](RenderPassEncoder&) -> Result<void> {
                ADD_FAILURE() << "Opened an encoder for an invalid attachment";
                return {};
            }
        );
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
    }
}

TEST_F(MetalFrameDepth, StoresAndSamplesDistinctDepthOnAllSixCubeFaces) {
    MetalContext context;
    MetalResourcePool resources{{}, context};
    MetalFrameDepthTextures cache{resources};
    auto* commands = context.commandQueue().commandBuffer();
    MetalRenderPassRecorder recorder{resources, commands, cache};
    constexpr DepthTextureDescription description{
        .width = 32, .height = 32, .shape = TextureShape::cube
    };
    const auto cube = recorder.acquireSampledDepthTexture(description);
    ASSERT_TRUE(cube) << cube.error().message();
    auto* texture = resources.getTexture(*cube);
    ASSERT_NE(texture, nullptr);
    EXPECT_EQ(texture->textureType(), MTL::TextureTypeCube);
    EXPECT_EQ(texture->mipmapLevelCount(), 1);

    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct VertexInput { float2 position [[attribute(0)]]; };
        vertex float4 mark(VertexInput input [[stage_in]],
                           constant float& depth [[buffer(0)]]) {
            float2 position = input.position * 0.125 + float2(-0.5, 0.5);
            return float4(position, depth, 1);
        }
        kernel void probe(depthcube<float> cube [[texture(0)]],
                          device float* output [[buffer(0)]],
                          uint index [[thread_position_in_grid]]) {
            const float3 forward[] = {
                {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}
            };
            const float3 s[] = {
                {0,0,-1}, {0,0,1}, {1,0,0}, {1,0,0}, {1,0,0}, {-1,0,0}
            };
            const float3 t[] = {
                {0,-1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}, {0,-1,0}, {0,-1,0}
            };
            const float2 offsets[] = { {0,0}, {-0.5,-0.5}, {0.5,0.5} };
            uint face = index / 3;
            float2 uv = offsets[index % 3];
            float3 direction = forward[face] + uv.x * s[face] + uv.y * t[face];
            constexpr sampler nearest(filter::nearest, address::clamp_to_edge);
            output[index] = cube.sample(nearest, direction, level(0));
        }
    )";
    NS::Error* error = nullptr;
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), nullptr, &error
    ));
    ASSERT_TRUE(library) << parseMetalError(error);
    const auto readFunction = NS::TransferPtr(library->newFunction(
        NS::String::string("probe", NS::UTF8StringEncoding)
    ));
    ASSERT_TRUE(readFunction);
    const auto readPipeline = NS::TransferPtr(
        context.device().newComputePipelineState(readFunction.get(), &error)
    );
    ASSERT_TRUE(readPipeline) << parseMetalError(error);

    auto shader = MetalShader::create(
        library,
        {
            .entryPoints = {{ShaderStage::vertex, "mark"}},
            .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
            .uniforms = {{0, sizeof(f32), "depth"}},
        }
    );
    ASSERT_TRUE(shader) << shader.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.depth = DepthFormat::depth32float},
        .shader = resources.registerShader(std::move(*shader)),
        .vertexLayout = test::fullscreenTriangleLayout(),
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
    });
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    ASSERT_TRUE(triangle) << triangle.error().message();

    constexpr std::array faces{
        CubeFace::positiveX, CubeFace::negativeX, CubeFace::positiveY,
        CubeFace::negativeY, CubeFace::positiveZ, CubeFace::negativeZ,
    };
    constexpr auto sampleCount = faces.size() * 3;
    std::array<f32, sampleCount> expected;
    for (u32 i = 0; i < faces.size(); ++i) {
        const f32 clear = 0.625f + f32(i) * 0.0625f;
        const f32 mark = 0.125f + f32(i) * 0.0625f;
        const bool clearOnly = faces[i] == CubeFace::negativeZ;
        const auto block = ShaderParameterBlock::fromValue("depth", mark);
        const auto r = recorder.renderPass(
            {.depthAttachment =
                 DepthAttachment{
                     .target = DepthCubeFace{*cube, faces[i]},
                     .clearDepth = clear,
                     .storeOp = StoreOp::store
                 }},
            [&](RenderPassEncoder& encoder) -> Result<void> {
                if (clearOnly) {
                    return {};
                }
                if (const auto r = encoder.setPipeline(*pipeline); not r) {
                    return r;
                }
                if (const auto r =
                        encoder.setVertexBuffer({.handle = *triangle});
                    not r) {
                    return r;
                }
                const auto r =
                    encoder.setShaderParameters(std::span{&block, 1}, {});
                if (not r) {
                    return r;
                }
                return encoder.draw(3);
            }
        );
        ASSERT_TRUE(r) << r.error().message();
        expected[i * 3] = clear;
        expected[i * 3 + 1] = clearOnly ? clear : mark;
        expected[i * 3 + 2] = clear;
    }

    const auto output = NS::TransferPtr(context.device().newBuffer(
        sizeof(expected), MTL::ResourceStorageModeShared
    ));
    ASSERT_TRUE(output);
    auto* encoder = commands->computeCommandEncoder();
    ASSERT_NE(encoder, nullptr);
    encoder->setComputePipelineState(readPipeline.get());
    encoder->setTexture(texture, 0);
    encoder->setBuffer(output.get(), 0, 0);
    encoder->dispatchThreads({sampleCount, 1, 1}, {sampleCount, 1, 1});
    encoder->endEncoding();

    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted)
        << parseMetalError(commands->error());
    const auto* samples = static_cast<const f32*>(output->contents());
    for (u32 i = 0; i < expected.size(); ++i) {
        EXPECT_FLOAT_EQ(samples[i], expected[i]) << "Cube sample " << i;
    }
}

TEST_F(MetalFrameDepth, KeepsOnlyAllocationsUsedByTheLatestRecording) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 2;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    std::array<TextureHandle, 2> handles;
    const auto frame =
        device->trySubmitFrame([&](auto& recorder) -> Result<void> {
            for (u64 i = 0; const auto description : {smallDepth, wideDepth}) {
                const auto depth =
                    recorder.acquireSampledDepthTexture(description);
                if (not depth) {
                    return Error::unexpected(depth.error());
                }
                handles[i++] = *depth;
            }
            return {};
        });
    ASSERT_TRUE(frame) << frame.error().message();
    EXPECT_NE(handles.front(), handles.back());

    device->waitIdle();
    const auto reused = recordDepthFrame(*device, wideDepth);
    ASSERT_TRUE(reused) << reused.error().message();
    EXPECT_EQ(*reused, handles.back());
    EXPECT_FALSE(device->validateResources({.textures = {handles.front()}}));
}

TEST_F(MetalFrameDepth, ExhaustionReleasesTheFailedFrameAndItsTextures) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 1;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    TextureHandle acquired;
    const auto frame =
        device->trySubmitFrame([&](auto& recorder) -> Result<void> {
            const auto depth = recorder.acquireSampledDepthTexture(smallDepth);
            if (not depth) {
                return Error::unexpected(depth.error());
            }
            acquired = *depth;
            const auto second = recorder.acquireSampledDepthTexture(smallDepth);
            if (not second) {
                return Error::unexpected(second.error());
            }
            return {};
        });
    ASSERT_FALSE(frame);
    EXPECT_EQ(frame.error().message(), "Texture table is full");
    EXPECT_TRUE(acquired.valid());
    EXPECT_FALSE(device->validateResources({.textures = {acquired}}));

    const auto retry = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(retry) << retry.error().message();
    EXPECT_NE(*retry, acquired);
}

TEST_F(MetalFrameDepth, DestroysCachedTextureHandlesWithTheCache) {
    MetalContext context;
    MetalResourcePool resources{{}, context};
    TextureHandle handle;
    {
        MetalFrameDepthTextures cache{resources};
        const auto depth = cache.acquire(smallDepth);
        ASSERT_TRUE(depth) << depth.error().message();
        handle = *depth;
        cache.finishRecording();
        EXPECT_NE(resources.getTexture(handle), nullptr);
    }
    EXPECT_EQ(resources.getTexture(handle), nullptr);
}

}  // namespace
