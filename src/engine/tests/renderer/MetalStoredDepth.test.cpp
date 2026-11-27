#include <gtest/gtest.h>

#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/platform/metal/MetalRenderFrameRecorder.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"

namespace {
using namespace sl;

void expectStoredDepth(
    MetalContext& context, MetalResourcePool& resources,
    MTL::CommandBuffer* commands,
    const ShaderResourceDependencies& dependencies, float expectedCenter
) {
    // Read the center and corner through the production indexed texture table.
    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct Textures { array<depth2d<float>, 2> depth; };
        vertex float4 vertexMain(uint id [[vertex_id]]) {
            const float2 p[] = {float2(-1,-1), float2(3,-1), float2(-1,3)};
            return float4(p[id],0,1);
        }
        fragment float4 fragmentMain(constant Textures& textures [[buffer(0)]]) {
            constexpr sampler nearest(coord::normalized, filter::nearest);
            return float4(textures.depth[1].sample(nearest,float2(0.5)),
                          textures.depth[1].sample(nearest,float2(0.0625)),0,1);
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
    auto vertex = NS::TransferPtr(library->newFunction(
        NS::String::string("vertexMain", NS::UTF8StringEncoding)
    ));
    auto fragment = NS::TransferPtr(library->newFunction(
        NS::String::string("fragmentMain", NS::UTF8StringEncoding)
    ));
    auto descriptor =
        NS::TransferPtr(MTL::RenderPipelineDescriptor::alloc()->init());
    descriptor->setVertexFunction(vertex.get());
    descriptor->setFragmentFunction(fragment.get());
    descriptor->colorAttachments()->object(0)->setPixelFormat(
        MTL::PixelFormatRGBA32Float
    );
    auto readPipeline = NS::TransferPtr(
        context.device().newRenderPipelineState(descriptor.get(), &error)
    );
    ASSERT_TRUE(readPipeline) << parseMetalError(error);
    auto* outputDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA32Float, 1, 1, false
    );
    outputDescription->setUsage(MTL::TextureUsageRenderTarget);
    auto output =
        NS::TransferPtr(context.device().newTexture(outputDescription));
    ASSERT_TRUE(output);
    auto* reader = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = reader->colorAttachments()->object(0);
    color->setTexture(output.get());
    color->setStoreAction(MTL::StoreActionStore);
    auto* native = commands->renderCommandEncoder(reader);
    ASSERT_NE(native, nullptr);
    native->setRenderPipelineState(readPipeline.get());
    {
        MetalRenderPassEncoder encoder{resources, native, *reader};
        ShaderDescription shader{
            .resourceTables = {
                {"textures", 0, 16, {{ShaderResourceKind::texture, 2, 0, 8, 0}}}
            }
        };
        const auto r = encoder.setShaderParameters(shader, {}, dependencies);
        ASSERT_TRUE(r) << r.error().message();
        encoder.draw(3);
    }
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
    const auto* samples = static_cast<const float*>(readback->contents());
    EXPECT_FLOAT_EQ(samples[0], expectedCenter);
    EXPECT_FLOAT_EQ(samples[1], 0.75f);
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
        {.width = 1, .height = 1, .pixels = {0, 0, 0, 0}}
    );
    ASSERT_TRUE(image);
    EXPECT_FALSE(resources.createDepthTexture({.width = 0, .height = 8}));
    EXPECT_FALSE(resources.createDepthTexture(
        {.width = 8, .height = maxTextureDimension2D + 1}
    ));
    const auto depth = resources.createDepthTexture({.width = 8, .height = 8});
    ASSERT_TRUE(depth);
    ASSERT_EQ(depth->id, 1u);
    const ShaderResourceDependencies dependencies{.textures = {*depth}};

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
    MetalRenderFrameRecorder recorder{resources, commands};
    RenderPassDescription pass{
        .depthAttachment = DepthAttachment{
            .texture = *depth, .clearDepth = 0.75f, .storeOp = StoreOp::store
        }
    };
    const auto record = [&](RenderPassEncoder& encoder) -> Result<void> {
        const auto formats = encoder.attachmentFormats();
        if (not formats) {
            return Error::unexpected(formats.error());
        }
        EXPECT_FALSE(formats->color);
        EXPECT_EQ(formats->depth, DepthFormat::depth32float);
        const auto feedback = encoder.setShaderParameters({}, {}, dependencies);
        EXPECT_FALSE(feedback);
        auto r = encoder.setShaderParameters({}, {}, {});
        if (not r) {
            return r;
        }
        if (drawTriangle) {
            EXPECT_FALSE(encoder.setPipeline(colorPipeline));
            r = encoder.setPipeline(depthPipeline);
            if (not r) {
                return r;
            }
            r = encoder.setVertexBuffer({.handle = vertices});
            if (not r) {
                return r;
            }
            encoder.draw(3);
        }
        return {};
    };
    auto invalid = pass;
    invalid.depthAttachment->texture = *image;
    EXPECT_FALSE(recorder.renderPass(invalid, record));
    auto r = recorder.renderPass(pass, record);
    ASSERT_TRUE(r) << r.error().message();

    expectStoredDepth(
        context, resources, commands, dependencies, drawTriangle ? 0.0f : 0.75f
    );

    resources.destroyTexture(*depth);
    EXPECT_FALSE(resources.validateResources(dependencies));
    auto replacement = resources.createDepthTexture({.width = 8, .height = 8});
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->id, depth->id);
    auto* nextCommands = context.commandQueue().commandBuffer();
    MetalRenderFrameRecorder next{resources, nextCommands};
    EXPECT_FALSE(next.renderPass(pass, record));
}

INSTANTIATE_TEST_SUITE_P(
    MetalDepth, StoredDepth, ::testing::Bool(),
    [](const ::testing::TestParamInfo<bool>& info) {
        return info.param ? "Draw" : "Clear";
    }
);

}  // namespace
