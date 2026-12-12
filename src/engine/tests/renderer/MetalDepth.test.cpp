#include <CoreGraphics/CGColorSpace.h>
#include <gtest/gtest.h>

#include <array>
#include <kcore/io/FileSystem.hh>
#include <limits>

#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/geometry/GeometryDataBuilder.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/platform/metal/MetalDevice.hh"
#include "starlight/platform/metal/MetalGraphicsPipeline.hh"
#include "starlight/platform/metal/MetalRenderPassRecorder.hh"
#include "starlight/platform/metal/MetalResourcePool.hh"
#include "starlight/renderer/frame/DrawListEncoder.hh"
#include "starlight/renderer/primitives/PrimitivePool.hh"

namespace {

class DepthSurface : public sl::MetalRenderSurfaceProvider {
   public:
    explicit DepthSurface() : m_layer(NS::RetainPtr(CA::MetalLayer::layer())) {}

    CA::MetalLayer* getLayer() override { return m_layer.get(); }

   private:
    NS::SharedPtr<CA::MetalLayer> m_layer;
};

TEST(MetalDepth, RecordsTwoBatchesWithDifferentDepthStatesInOnePass) {
    using namespace sl;
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_TRIANGLE_SHADER)) {
        GTEST_SKIP() << "Compile the triangle shader";
    }

    const Config config;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    PrimitivePool primitives{*device};
    DrawListEncoder encoder{*device, primitives};
    const auto description =
        ShaderLoader::loadShaderDescription(STARLIGHT_TRIANGLE_SHADER);
    ASSERT_TRUE(description) << description.error().message();
    const auto shader = device->createShader(*description);
    ASSERT_TRUE(shader) << shader.error().message();
    const Vec3f normal{0, 0, 1};
    const auto geometry = GeometryDataBuilder<Vertex3>{}
                              .addVertex(Vec3f{-1, -1, 0}, normal)
                              .addVertex(Vec3f{1, -1, 0}, normal)
                              .addVertex(Vec3f{0, 1, 0}, normal)
                              .addIndices({0, 1, 2})
                              .build();
    const auto triangle = primitives.createPrimitive(geometry);
    ASSERT_TRUE(triangle) << triangle.error().message();

    const DrawGroup item{
        .primitives = {{.primitive = *triangle}}, .shader = *shader
    };
    const auto draws = std::make_shared<const DrawGroupList>(std::vector{item});
    const PassPlan pass{
        .description =
            {
                .colorAttachments =
                    {{.target = FrameColorId{0}, .loadOp = LoadOp::clear}},
                .depthAttachment = PassDepth{.target = Depth2D{{0}}},
            },
        .drawLists = {
            {.draws = draws,
             .depth = {.compare = DepthCompare::less, .writeEnabled = true}},
            {.draws = draws, .depth = {.compare = DepthCompare::equal}},
        },
    };
    const FramePlan frame{
        .passes = {pass},
        .depthTextures = {{.width = 8, .height = 8}},
        .colorTextures = {{.width = 8, .height = 8}},
    };
    const auto submitted =
        device->trySubmitFrame([&](RenderPassRecorder& recorder) {
            return encoder.encode(recorder, frame);
        });
    ASSERT_TRUE(submitted) << submitted.error().message();
    device->waitIdle();
    encoder.destroyPipelinesForShader(*shader);
    primitives.destroyPrimitive(*triangle);
    device->destroyShader(*shader);
}

TEST(MetalDepth, ReusesResizesAndReleasesSurfaceAttachments) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available) {
        GTEST_SKIP() << "A Metal device is required";
    }
    sl::MetalContext context;
    sl::MetalResourcePool resources{{}, context};
    const auto surface =
        resources.attachSurface(std::make_shared<DepthSurface>());
    ASSERT_TRUE(surface);
    EXPECT_FALSE(resources.acquireDepthTexture(*surface, 0, 1));
    EXPECT_FALSE(resources.acquireDepthTexture(
        *surface, 1, sl::maxTextureDimension2D + 1
    ));
    const auto first = resources.acquireDepthTexture(*surface, 1, 1);
    ASSERT_TRUE(first);
    auto retained = NS::RetainPtr(*first);
    EXPECT_EQ(retained->pixelFormat(), MTL::PixelFormatDepth32Float);
    EXPECT_EQ(retained->storageMode(), MTL::StorageModePrivate);
    const auto reused = resources.acquireDepthTexture(*surface, 1, 1);
    ASSERT_TRUE(reused);
    EXPECT_EQ(*first, *reused);
    const auto resized = resources.acquireDepthTexture(*surface, 2, 3);
    ASSERT_TRUE(resized);
    EXPECT_NE(retained.get(), *resized);
    EXPECT_EQ((*resized)->width(), 2);
    EXPECT_EQ((*resized)->height(), 3);
    resources.destroySurface(*surface);
    EXPECT_FALSE(resources.acquireDepthTexture(*surface, 1, 1));
    EXPECT_EQ(retained->width(), 1);
}

TEST(MetalDepth, RecordsDepthPassThroughSurfaceRecorder) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available) {
        GTEST_SKIP() << "A Metal device is required";
    }
    sl::MetalContext context;
    sl::MetalResourcePool resources{{}, context};
    auto provider = std::make_shared<DepthSurface>();
    provider->getLayer()->setDrawableSize(CGSize{8, 8});
    const auto surface = resources.attachSurface(provider);
    ASSERT_TRUE(surface);
    EXPECT_EQ(
        provider->getLayer()->pixelFormat(), MTL::PixelFormatBGRA8Unorm_sRGB
    );
    const auto colorSpace = provider->getLayer()->colorspace();
    ASSERT_NE(colorSpace, nullptr);
    const auto colorSpaceName = CGColorSpaceGetName(colorSpace);
    ASSERT_NE(colorSpaceName, nullptr);
    EXPECT_TRUE(CFEqual(colorSpaceName, kCGColorSpaceSRGB));

    const sl::ColorAttachment color{
        .target = *surface,
        .loadOp = sl::LoadOp::clear,
        .storeOp = sl::StoreOp::store,
        .clearColor = sl::Vec4f{0.0f},
    };
    auto* commands = context.commandQueue().commandBuffer();
    sl::MetalFrameTextures depthTextures{resources};
    sl::MetalRenderPassRecorder recorder{resources, commands, depthTextures};
    const auto preflight = recorder.acquireDrawableSize(*surface);
    ASSERT_TRUE(preflight) << preflight.error().message();
    EXPECT_EQ(*preflight, (sl::Vec2u{8, 8}));
    provider->getLayer()->setDrawableSize(CGSize{16, 16});
    const auto acquired = recorder.acquireDrawableSize(*surface);
    ASSERT_TRUE(acquired) << acquired.error().message();
    EXPECT_EQ(*acquired, *preflight);
    const sl::RenderPassDescription pass{
        .colorAttachments = std::span(&color, 1),
        .depthAttachment = sl::DepthAttachment{}
    };
    const sl::RenderPassCallback record =
        [](sl::RenderPassEncoder&) -> sl::Result<void> { return {}; };
    EXPECT_FALSE(recorder.renderPass({}, record));
    auto invalid = pass;
    for (const auto clear :
         {-1.0f, 2.0f, std::numeric_limits<float>::quiet_NaN()}) {
        invalid.depthAttachment->clearDepth = clear;
        EXPECT_FALSE(recorder.renderPass(invalid, record));
    }
    invalid = pass;
    invalid.depthAttachment->format = static_cast<sl::DepthFormat>(-1);
    EXPECT_FALSE(recorder.renderPass(invalid, record));
    invalid = pass;
    invalid.colorAttachments = {};
    EXPECT_FALSE(recorder.renderPass(invalid, record));
    const auto r = recorder.renderPass(
        pass, [](sl::RenderPassEncoder& encoder) -> sl::Result<void> {
            const auto formats = encoder.attachmentFormats();
            if (not formats) {
                return sl::Error::unexpected(formats.error());
            }
            EXPECT_EQ(formats->color, sl::TextureFormat::bgra8unormSrgb);
            return {};
        }
    );
    ASSERT_TRUE(r) << r.error().message();

    auto otherProvider = std::make_shared<DepthSurface>();
    otherProvider->getLayer()->setDrawableSize(CGSize{8, 8});
    const auto otherSurface = resources.attachSurface(otherProvider);
    ASSERT_TRUE(otherSurface);
    auto otherColor = color;
    otherColor.target = *otherSurface;
    const std::array colors{color, otherColor};
    const auto clear =
        recorder.renderPass({.colorAttachments = colors}, record);
    ASSERT_TRUE(clear) << clear.error().message();

    commands->commit();
    commands->waitUntilCompleted();
    EXPECT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
    resources.destroySurface(*surface);
}

TEST(MetalDepth, NearFragmentsWinInEitherOrderAndSurviveAttachmentReplacement) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available) {
        GTEST_SKIP() << "A Metal device is required";
    }
    sl::MetalContext context;
    sl::MetalResourcePool resources{{}, context};
    const auto surface =
        resources.attachSurface(std::make_shared<DepthSurface>());
    ASSERT_TRUE(surface);
    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct Output { float4 position [[position]]; float3 color; };
        vertex Output vertexMain(uint id [[vertex_id]], constant float4& data [[buffer(0)]]) {
            const float2 p[] = {float2(-1, -1), float2(3, -1), float2(-1, 3)};
            return {float4(p[id], data.x, 1), data.yzw};
        }
        fragment float4 fragmentMain(Output input [[stage_in]]) {
            return float4(input.color, 1);
        }
    )";
    NS::Error* error = nullptr;
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), nullptr, &error
    ));
    ASSERT_TRUE(library) << sl::parseMetalError(error);
    auto vertex = NS::TransferPtr(library->newFunction(
        NS::String::string("vertexMain", NS::UTF8StringEncoding)
    ));
    auto fragment = NS::TransferPtr(library->newFunction(
        NS::String::string("fragmentMain", NS::UTF8StringEncoding)
    ));
    auto* targetDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA8Unorm, 1, 1, false
    );
    targetDescription->setStorageMode(MTL::StorageModeShared);
    targetDescription->setUsage(MTL::TextureUsageRenderTarget);
    auto target =
        NS::TransferPtr(context.device().newTexture(targetDescription));
    ASSERT_TRUE(target);
    const std::array<float, 4> near{0.2f, 1, 0, 0};
    const std::array<float, 4> far{0.8f, 0, 0, 1};
    struct DepthCase {
        sl::Opt<sl::DepthFormat> format;
        sl::DepthState state;
    };
    const std::array states{
        DepthCase{},
        DepthCase{.format = sl::DepthFormat::depth32float},
        DepthCase{
            .format = sl::DepthFormat::depth32float,
            .state = {.compare = sl::DepthCompare::less},
        },
        DepthCase{
            .format = sl::DepthFormat::depth32float,
            .state = {.compare = sl::DepthCompare::less, .writeEnabled = true},
        },
    };
    for (const auto& [format, state] : states) {
        const auto depthState =
            sl::MetalGraphicsPipeline::createDepthState(context, state, format);
        ASSERT_TRUE(depthState);
        auto descriptor =
            NS::TransferPtr(MTL::RenderPipelineDescriptor::alloc()->init());
        descriptor->setVertexFunction(vertex.get());
        descriptor->setFragmentFunction(fragment.get());
        descriptor->colorAttachments()->object(0)->setPixelFormat(
            MTL::PixelFormatRGBA8Unorm
        );
        if (format) {
            descriptor->setDepthAttachmentPixelFormat(
                MTL::PixelFormatDepth32Float
            );
        }
        auto pipeline = NS::TransferPtr(
            context.device().newRenderPipelineState(descriptor.get(), &error)
        );
        ASSERT_TRUE(pipeline) << sl::parseMetalError(error);
        for (const bool nearFirst : {false, true}) {
            auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
            auto* color = pass->colorAttachments()->object(0);
            color->setTexture(target.get());
            color->setLoadAction(MTL::LoadActionClear);
            color->setStoreAction(MTL::StoreActionStore);
            if (format) {
                const auto depth =
                    resources.acquireDepthTexture(*surface, 1, 1);
                ASSERT_TRUE(depth);
                pass->depthAttachment()->setTexture(*depth);
                pass->depthAttachment()->setLoadAction(MTL::LoadActionClear);
                pass->depthAttachment()->setStoreAction(
                    MTL::StoreActionDontCare
                );
                const bool readOnly = state.compare == sl::DepthCompare::less &&
                                      not state.writeEnabled;
                pass->depthAttachment()->setClearDepth(readOnly ? 0.5 : 1.0);
            }
            auto* commands = context.commandQueue().commandBuffer();
            ASSERT_TRUE(commands->retainedReferences());
            auto* encoder = commands->renderCommandEncoder(pass);
            ASSERT_NE(encoder, nullptr);
            encoder->setRenderPipelineState(pipeline.get());
            if (format) {
                encoder->setDepthStencilState(depthState->get());
            }
            const auto& first = nearFirst ? near : far;
            const auto& second = nearFirst ? far : near;
            encoder->setVertexBytes(first.data(), sizeof(first), 0);
            encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, 0u, 3u, 1u);
            encoder->setVertexBytes(second.data(), sizeof(second), 0);
            encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, 0u, 3u, 1u);
            encoder->endEncoding();
            // The submitted command must keep the old attachment alive after
            // resize.
            pass->depthAttachment()->setTexture(nullptr);
            ASSERT_TRUE(resources.acquireDepthTexture(*surface, 2, 2));
            commands->commit();
            commands->waitUntilCompleted();
            ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
            std::array<sl::Byte, 4> pixel;
            target->getBytes(
                pixel.data(), pixel.size(), MTL::Region(0, 0, 1, 1), 0
            );
            const bool expectRed =
                state.compare == sl::DepthCompare::less || not nearFirst;
            EXPECT_EQ(
                pixel, (expectRed ? std::array<sl::Byte, 4>{255, 0, 0, 255}
                                  : std::array<sl::Byte, 4>{0, 0, 255, 255})
            );
        }
    }
    resources.destroySurface(*surface);
}

}  // namespace
