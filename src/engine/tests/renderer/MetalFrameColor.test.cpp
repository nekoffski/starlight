#include <gtest/gtest.h>

#include <array>

#include "MetalTestPipeline.hh"
#include "starlight/platform/metal/MetalDevice.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"

namespace {
using namespace sl;

class MetalFrameColor : public ::testing::Test {
    void SetUp() override {
        auto device = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        if (not device || not device->supportsFamily(MTL::GPUFamilyMetal3)) {
            GTEST_SKIP() << "A Metal 3 device is required";
        }
    }

    NS::SharedPtr<NS::AutoreleasePool> m_pool{
        NS::TransferPtr(NS::AutoreleasePool::alloc()->init())
    };
};

constexpr ColorTextureDescription colorDescription{.width = 2, .height = 1};

Result<TextureHandle> recordColorFrame(
    RenderDevice& device, const ColorTextureDescription& description
) {
    TextureHandle handle;
    const auto r = device.trySubmitFrame([&](auto& recorder) -> Result<void> {
        const auto color = recorder.acquireSampledColorTexture(description);
        if (not color) {
            return Error::unexpected(color.error());
        }
        handle = *color;
        const std::array attachments{ColorAttachment{
            .target = handle, .loadOp = LoadOp::clear, .clearColor = Vec4f{0.0f}
        }};
        return recorder.renderPass(
            {.colorAttachments = attachments},
            [](RenderPassEncoder&) -> Result<void> { return {}; }
        );
    });
    if (not r) {
        return Error::unexpected(r.error());
    }
    return handle;
}

TEST_F(MetalFrameColor, ReusesOnlyTheCompletedSlotAndReplacesResizedTargets) {
    Config config;
    config.renderer.maxFramesInFlight = 2;
    config.renderer.maxTextures = 2;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    const auto first = recordColorFrame(*device, colorDescription);
    ASSERT_TRUE(first) << first.error().message();
    const auto second = recordColorFrame(*device, colorDescription);
    ASSERT_TRUE(second) << second.error().message();
    EXPECT_NE(*first, *second);
    device->waitIdle();

    const auto reused = recordColorFrame(*device, colorDescription);
    ASSERT_TRUE(reused) << reused.error().message();
    EXPECT_EQ(*reused, *first);

    const auto resized = recordColorFrame(*device, {.width = 3, .height = 1});
    ASSERT_TRUE(resized) << resized.error().message();
    EXPECT_EQ(resized->id, second->id);
    EXPECT_NE(*resized, *second);
    EXPECT_FALSE(device->validateResources({.textures = {*second}}));
    EXPECT_TRUE(device->validateResources({.textures = {*first}}));
}

TEST_F(MetalFrameColor, ReleasesAllocationsFromAnUnsubmittedFrame) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 1;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    TextureHandle acquired;
    const auto r = device->trySubmitFrame([&](auto& recorder) -> Result<void> {
        const auto color =
            recorder.acquireSampledColorTexture(colorDescription);
        if (not color) {
            return Error::unexpected(color.error());
        }
        acquired = *color;
        const auto extra =
            recorder.acquireSampledDepthTexture({.width = 2, .height = 1});
        if (not extra) {
            return Error::unexpected(extra.error());
        }
        return {};
    });
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Texture table is full");
    EXPECT_TRUE(acquired.valid());
    EXPECT_FALSE(device->validateResources({.textures = {acquired}}));
    const auto retry = recordColorFrame(*device, colorDescription);
    ASSERT_TRUE(retry) << retry.error().message();
    EXPECT_NE(*retry, acquired);
}

TEST_F(MetalFrameColor, ValidatesColorDescriptionsAndAttachmentHandles) {
    MetalContext context;
    MetalResourcePool resources{{}, context};
    MetalFrameTextures cache{resources};
    auto* commands = context.commandQueue().commandBuffer();
    ASSERT_NE(commands, nullptr);
    MetalRenderPassRecorder recorder{resources, commands, cache};
    EXPECT_FALSE(recorder.acquireSampledColorTexture({}));
    EXPECT_FALSE(recorder.acquireSampledColorTexture(
        {.width = 2, .height = maxTextureDimension2D + 1}
    ));
    EXPECT_FALSE(recorder.acquireSampledColorTexture(
        {.width = 2, .height = 1, .format = TextureFormat::rgba8unorm}
    ));
    const auto depth =
        recorder.acquireSampledDepthTexture({.width = 2, .height = 1});
    ASSERT_TRUE(depth) << depth.error().message();
    const auto uploaded = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 255, 255, 255}}
    );
    ASSERT_TRUE(uploaded) << uploaded.error().message();
    const auto color = recorder.acquireSampledColorTexture(colorDescription);
    ASSERT_TRUE(color) << color.error().message();
    const auto* texture = resources.getTexture(*color);
    ASSERT_NE(texture, nullptr);
    EXPECT_EQ(texture->pixelFormat(), MTL::PixelFormatRGBA16Float);
    EXPECT_EQ(texture->storageMode(), MTL::StorageModePrivate);
    EXPECT_EQ(texture->hazardTrackingMode(), MTL::HazardTrackingModeTracked);
    EXPECT_EQ(texture->mipmapLevelCount(), 1);
    EXPECT_EQ(texture->sampleCount(), 1);
    const TextureHandle stale{color->id, color->generation + 1};
    for (const auto handle : {*depth, *uploaded, stale}) {
        const std::array attachments{
            ColorAttachment{.target = handle, .loadOp = LoadOp::clear}
        };
        const auto r = recorder.renderPass(
            {.colorAttachments = attachments},
            [](RenderPassEncoder&) -> Result<void> {
                ADD_FAILURE() << "Rejected attachment reached the callback";
                return {};
            }
        );
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), "Invalid color texture target");
    }
}

TEST_F(MetalFrameColor, StoresAndSamplesTwoValuesAboveOne) {
    MetalContext context;
    MetalResourcePool resources{{}, context};
    MetalFrameTextures cache{resources};
    auto* commands = context.commandQueue().commandBuffer();
    ASSERT_NE(commands, nullptr);
    MetalRenderPassRecorder recorder{resources, commands, cache};
    const auto color = recorder.acquireSampledColorTexture(colorDescription);
    ASSERT_TRUE(color) << color.error().message();

    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct VertexInput { float2 position [[attribute(0)]]; };
        struct Resources { array<texture2d<float>, 1> textures; };

        vertex float4 fullscreen(VertexInput input [[stage_in]]) {
            return float4(input.position, 0, 1);
        }
        fragment float4 writeHdr(float4 position [[position]]) {
            return float4(position.x < 1.0 ? 2.0 : 4.0, 0, 0, 1);
        }
        fragment float4 readHdr(float4 position [[position]],
            constant Resources& resources [[buffer(0)]],
            constant uint4& indices [[buffer(1)]]) {
            float value = resources.textures[indices.x].read(uint2(position.xy)).r;
            return float4(value / 8.0, 0, 0, 1);
        }
    )";
    auto options = NS::TransferPtr(MTL::CompileOptions::alloc()->init());
    options->setLanguageVersion(MTL::LanguageVersion3_0);
    NS::Error* error = nullptr;
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), options.get(),
        &error
    ));
    ASSERT_TRUE(library) << parseMetalError(error);
    const ShaderDescription producer{
        .entryPoints =
            {{ShaderStage::vertex, "fullscreen"},
             {ShaderStage::fragment, "writeHdr"}},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
    };
    auto shader = MetalShader::create(library, producer);
    ASSERT_TRUE(shader) << shader.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::rgba16float},
        .shader = resources.registerShader(std::move(*shader)),
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    auto consumer = producer;
    consumer.entryPoints.at(ShaderStage::fragment) = "readHdr";
    consumer.uniforms = {{1, sizeof(Vec4u), "indices"}};
    consumer.resourceTables = {
        {"resources", 0, 8, {{ShaderResourceKind::colorTexture, 1, 0, 8, 0}}}
    };
    const auto readPipeline =
        test::createColorPipeline(resources, library, consumer);
    ASSERT_TRUE(readPipeline) << readPipeline.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle) << triangle.error().message();

    const ShaderResourceDependencies sampled{.textures = {*color}};
    const std::array attachments{ColorAttachment{
        .target = *color, .loadOp = LoadOp::clear, .storeOp = StoreOp::store
    }};
    const auto written = recorder.renderPass(
        {.colorAttachments = attachments},
        [&](RenderPassEncoder& encoder) -> Result<void> {
            if (const auto r = encoder.setPipeline(*pipeline); not r) {
                return r;
            }
            const auto feedback = encoder.setShaderParameters({}, sampled);
            EXPECT_FALSE(feedback);
            if (not feedback) {
                EXPECT_EQ(
                    feedback.error().message(),
                    "Cannot sample the active color attachment"
                );
            }
            if (const auto r = encoder.setShaderParameters({}, {}); not r) {
                return r;
            }
            if (const auto r = encoder.setVertexBuffer({.handle = *triangle});
                not r) {
                return r;
            }
            return encoder.draw(3);
        }
    );
    ASSERT_TRUE(written) << written.error().message();

    auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, colorDescription.width,
        colorDescription.height, false
    );
    outputDescription->setUsage(MTL::TextureUsageRenderTarget);
    outputDescription->setStorageMode(MTL::StorageModeShared);
    auto output =
        NS::TransferPtr(context.device().newTexture(outputDescription));
    ASSERT_TRUE(output);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    pass->colorAttachments()->object(0)->setTexture(output.get());
    pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionStore);
    auto* native = commands->renderCommandEncoder(pass);
    ASSERT_NE(native, nullptr);
    {
        MetalRenderPassEncoder encoder{resources, native, *pass};
        ASSERT_TRUE(encoder.setPipeline(*readPipeline));
        ASSERT_TRUE(encoder.setVertexBuffer({.handle = *triangle}));
        const std::array blocks{ShaderParameterBlock::fromValue(
            "indices", Vec4u{color->id, 0, 0, 0}
        )};
        const auto bound = encoder.setShaderParameters(blocks, sampled);
        ASSERT_TRUE(bound) << bound.error().message();
        ASSERT_TRUE(encoder.draw(3));
    }
    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
    std::array<u8, 8> bytes{};
    output->getBytes(bytes.data(), bytes.size(), MTL::Region(0, 0, 2, 1), 0);
    EXPECT_NEAR(bytes[2], 64, 1);
    EXPECT_NEAR(bytes[6], 128, 1);
}
}  // namespace
