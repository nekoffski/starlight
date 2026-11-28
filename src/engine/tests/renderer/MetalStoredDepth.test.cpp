#include <gtest/gtest.h>

#include "MetalTestPipeline.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"
#include "starlight/platform/metal/MetalRenderPassRecorder.hh"
#include "starlight/renderer/frontend/RenderGraph.hh"

namespace {
using namespace sl;

class ReadbackPassRecorder : public RenderPassRecorder {
   public:
    explicit ReadbackPassRecorder(
        MetalRenderPassRecorder& recorder, MetalResourcePool& resources,
        MTL::CommandBuffer& commands, MTL::RenderPassDescriptor& outputPass
    )
        : m_recorder(recorder),
          m_resources(resources),
          m_commands(commands),
          m_outputPass(outputPass) {}

    Result<TextureHandle> acquireSampledDepthTexture(
        const DepthTextureDescription& description
    ) override {
        return m_recorder.acquireSampledDepthTexture(description);
    }

    Result<void> renderPass(
        const RenderPassDescription& pass, const RenderPassCallback& record
    ) override {
        if (pass.colorAttachments.empty()) {
            return m_recorder.renderPass(pass, record);
        }

        auto* native = m_commands.renderCommandEncoder(&m_outputPass);
        if (not native) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Failed to open the readback pass"
            );
        }
        MetalRenderPassEncoder encoder{m_resources, native, m_outputPass};
        return record(encoder);
    }

   private:
    MetalRenderPassRecorder& m_recorder;
    MetalResourcePool& m_resources;
    MTL::CommandBuffer& m_commands;
    MTL::RenderPassDescriptor& m_outputPass;
};

constexpr FrameDepthId readbackDepth{5};

void expectStoredDepth(
    MetalContext& context, MetalResourcePool& resources,
    MTL::CommandBuffer* commands, MetalRenderPassRecorder& recorder,
    RenderGraph& graph, TextureHandle image, float expectedCenter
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
            std::span<const FrameDepthBinding> depthBindings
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
            const auto r = encoder.setShaderParameters(
                std::span(&depth.parameter, 1),
                {.textures = {image, depth.texture}}
            );
            if (not r) {
                return r;
            }
            return encoder.draw(3);
        }
    );
    ReadbackPassRecorder readbackRecorder{
        recorder, resources, *commands, *reader
    };
    const auto r = graph.record(readbackRecorder);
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
    MetalFrameDepthTextures depthTextures{resources};
    MetalRenderPassRecorder recorder{resources, commands, depthTextures};
    RenderPassDescription pass{
        .depthAttachment = DepthAttachment{
            .texture = *depth, .clearDepth = 0.75f, .storeOp = StoreOp::store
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
    invalid.depthAttachment->texture = *image;
    EXPECT_FALSE(recorder.renderPass(invalid, recordImported));
    ASSERT_TRUE(recorder.renderPass(pass, recordImported));
    RenderGraph graph;
    graph.addRenderPass(
        {.frameDepthOutput =
             FrameDepthOutput{
                 .id = readbackDepth,
                 .texture = {.width = 8, .height = 8},
                 .clearDepth = 0.75f,
             }},
        [&](RenderPassEncoder& encoder, std::span<const FrameDepthBinding>) {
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

}  // namespace
