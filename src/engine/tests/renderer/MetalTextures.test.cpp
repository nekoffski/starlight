#include <gtest/gtest.h>

#include <cmath>
#include <kcore/io/FileSystem.hh>
#include <tuple>

#include "../asset/EmbeddedImageFixture.hh"
#include "MetalTestPipeline.hh"
#include "starlight/asset/Texture.hh"
#include "starlight/asset/loaders/ImageLoader.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/camera/Camera.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/math/Math.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/DrawParameters.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/frame/RenderRequest.hh"

namespace {

TEST(MetalTextures, SamplesNonzeroIndicesAndRejectsStaleHandles) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    sl::MetalContext context;
    sl::MetalResourcePool resources{{}, context};
    auto image = sl::makeCheckerboard(4, 2);
    ASSERT_TRUE(image);
    auto unused = resources.createTexture(*image);
    auto texture = resources.createTexture(*image);
    auto unusedSampler = resources.createSampler({});
    auto sampler = resources.createSampler({});
    ASSERT_TRUE(unused);
    ASSERT_TRUE(texture);
    ASSERT_TRUE(unusedSampler);
    ASSERT_TRUE(sampler);
    ASSERT_EQ(texture->id, 1);
    ASSERT_EQ(sampler->id, 1);
    auto badImage = *image;
    badImage.pixels.pop_back();
    EXPECT_FALSE(resources.createTexture(badImage));
    badImage.format = sl::TextureFormat::rgba8unormSrgb;
    EXPECT_FALSE(resources.createTexture(badImage));

    badImage = *image;
    badImage.width = sl::maxTextureDimension2D + 1;
    EXPECT_FALSE(resources.createTexture(badImage));

    badImage = *image;
    badImage.format = sl::TextureFormat::bgra8unorm;
    EXPECT_FALSE(resources.createTexture(badImage));

    sl::SamplerDescription badSampler;
    badSampler.filter = static_cast<sl::TextureFilter>(-1);
    EXPECT_FALSE(resources.createSampler(badSampler));
    badSampler = {};
    badSampler.addressMode = static_cast<sl::TextureAddressMode>(-1);
    EXPECT_FALSE(resources.createSampler(badSampler));

    // Independent MSL fixture tests the production table encoder without an
    // Xcode toolchain.
    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct Resources { array<texture2d<float>, 2> textures; array<sampler, 2> samplers; };
        struct Params { uint textureIndex; uint samplerIndex; uint2 padding; };
        struct View { float4x4 worldToView; float4x4 viewToClip; };
        struct Output { float4 position [[position]]; float2 uv; };
        struct VertexInput { float2 position [[attribute(0)]]; };
        vertex Output vertexMain(VertexInput input [[stage_in]], constant float4x4& transform [[buffer(2)]],
            constant View& view [[buffer(3)]]) {
            return {view.viewToClip * view.worldToView * transform * float4(input.position,0,1),input.position * 0.5 + 0.5};
        }
        fragment float4 fragmentMain(Output input [[stage_in]],
            constant Resources& resources [[buffer(0)]], constant Params& draw [[buffer(1)]]) {
            return resources.textures[draw.textureIndex].sample(resources.samplers[draw.samplerIndex],input.uv);
        }
    )";
    auto options = NS::TransferPtr(MTL::CompileOptions::alloc()->init());
    options->setLanguageVersion(MTL::LanguageVersion3_0);
    NS::Error* error = nullptr;
    auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), options.get(),
        &error
    ));
    ASSERT_TRUE(library) << sl::parseMetalError(error);
    auto* targetDescription = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, 4, 4, false
    );
    targetDescription->setUsage(MTL::TextureUsageRenderTarget);
    targetDescription->setStorageMode(MTL::StorageModeShared);
    auto target =
        NS::TransferPtr(context.device().newTexture(targetDescription));
    ASSERT_TRUE(target);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    pass->colorAttachments()->object(0)->setTexture(target.get());
    pass->colorAttachments()->object(0)->setLoadAction(MTL::LoadActionClear);
    pass->colorAttachments()->object(0)->setClearColor(
        MTL::ClearColor{0, 0, 0, 0}
    );
    pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionStore);
    sl::ShaderDescription shader{
        .entryPoints =
            {{sl::ShaderStage::vertex, "vertexMain"},
             {sl::ShaderStage::fragment, "fragmentMain"}},
        .vertexInputs = sl::ShaderVertexInputs{{0, sl::ValueType::f32_2x1}},
    };
    shader.uniforms.push_back({1, 16, "draw"});
    shader.uniforms.push_back({2, sizeof(sl::Mat4f), "transform"});
    shader.uniforms.push_back({3, sizeof(sl::CameraMatrices), "view"});
    shader.resourceTables.push_back(
        {"resources",
         0,
         32,
         {{sl::ShaderResourceKind::colorTexture, 2, 0, 8, 0},
          {sl::ShaderResourceKind::sampler, 2, 16, 8, 0}}}
    );
    const auto pipeline =
        sl::test::createColorPipeline(resources, library, shader);
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    const auto triangle = sl::test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle);
    const std::array<sl::u32, 4> indices{texture->id, sampler->id, 0, 0};
    sl::RenderRequest request;
    auto& item = request.scene.drawGroups.emplace_back();
    item.parameters = {
        sl::ShaderParameterBlock::fromValue("draw", indices),
        sl::ShaderParameterBlock::fromValue("transform", sl::Mat4f{1.0f}),
    };
    request.views.emplace_back().parameters = {
        sl::ShaderParameterBlock::fromValue("view", sl::CameraMatrices{})
    };
    item.sampledResources = {.textures = {*texture}, .samplers = {*sampler}};
    request.resources = item.sampledResources;
    const auto& usage = item.sampledResources;
    auto* commandBuffer = context.commandQueue().commandBuffer();
    auto* nativeEncoder = commandBuffer->renderCommandEncoder(pass);
    ASSERT_NE(nativeEncoder, nullptr);
    {
        sl::MetalRenderPassEncoder encoder{resources, nativeEncoder, *pass};
        ASSERT_TRUE(encoder.setPipeline(*pipeline));
        EXPECT_FALSE(encoder.setShaderParameters({}, usage));
        {
            auto staleDependencies = usage;
            ++staleDependencies.textures.front().generation;
            const auto r = encoder.setShaderParameters({}, staleDependencies);
            ASSERT_FALSE(r);
            EXPECT_EQ(r.error().message(), "Invalid texture dependency");
        }
        const auto blocks = sl::combineShaderParameterBlocks(
            request.scene.drawGroups.front().parameters,
            request.views.front().parameters
        );
        const auto rejectsLayout = [&](const sl::ShaderDescription& invalid) {
            const auto handle =
                sl::test::createColorPipeline(resources, library, invalid);
            ASSERT_TRUE(handle) << handle.error().message();
            ASSERT_TRUE(encoder.setPipeline(*handle));
            EXPECT_FALSE(encoder.setShaderParameters(blocks, usage));
        };
        auto invalidShader = shader;
        invalidShader.uniforms.front().binding = sl::metalVertexBufferIndex;
        rejectsLayout(invalidShader);

        invalidShader = shader;
        invalidShader.resourceTables.front().binding =
            shader.uniforms.front().binding;
        rejectsLayout(invalidShader);

        invalidShader = shader;
        invalidShader.resourceTables.front().size =
            sl::metalMaxInlineBufferSize + 1;
        rejectsLayout(invalidShader);

        invalidShader = shader;
        invalidShader.resourceTables.front().arrays.front().stride = 0;
        rejectsLayout(invalidShader);

        invalidShader = shader;
        invalidShader.resourceTables.front().arrays.front().offset =
            shader.resourceTables.front().size;
        rejectsLayout(invalidShader);

        invalidShader = shader;
        invalidShader.resourceTables.front().size = 0;
        rejectsLayout(invalidShader);

        auto smallTableShader = shader;
        auto& table = smallTableShader.resourceTables.front();
        table.arrays[0].count = 1;
        table.arrays[1].count = 1;
        table.arrays[1].offset = table.arrays[0].stride;
        table.size = table.arrays[0].stride + table.arrays[1].stride;
        const sl::ShaderResourceDependencies smallTableReads{
            .textures = {*unused}, .samplers = {*unusedSampler}
        };
        auto frameReads = smallTableReads;
        frameReads.mergeWith(usage);
        const auto smallTable =
            sl::test::createColorPipeline(resources, library, smallTableShader);
        ASSERT_TRUE(smallTable) << smallTable.error().message();
        ASSERT_TRUE(encoder.setPipeline(*smallTable));
        const auto overflow = encoder.setShaderParameters(blocks, frameReads);
        ASSERT_FALSE(overflow);
        EXPECT_EQ(
            overflow.error().message(),
            "Resource index exceeds shader table capacity"
        );
        ASSERT_TRUE(encoder.setShaderParameters(blocks, smallTableReads));

        ASSERT_TRUE(encoder.setPipeline(*pipeline));
        const auto r = encoder.setShaderParameters(blocks, usage);
        ASSERT_TRUE(r) << r.error().message();
        ASSERT_TRUE(encoder.setVertexBuffer({.handle = *triangle}));
        ASSERT_TRUE(encoder.draw(3));
    }
    commandBuffer->commit();
    commandBuffer->waitUntilCompleted();
    ASSERT_EQ(commandBuffer->status(), MTL::CommandBufferStatusCompleted);
    std::array<sl::Byte, 64> pixels;
    target->getBytes(pixels.data(), 16, MTL::Region(0, 0, 4, 4), 0);
    EXPECT_TRUE(pixels[0] == sl::Byte(32) || pixels[0] == sl::Byte(240));
    EXPECT_EQ(pixels[0], pixels[1]);
    EXPECT_NE(pixels[0], pixels[8]);
    EXPECT_EQ(pixels[0], pixels[40]);
    EXPECT_EQ(pixels[3], sl::Byte(255));
    const auto translation =
        glm::translate(sl::Mat4f{1.0f}, sl::Vec3f{0.5f, 0.0f, 0.0f});
    const auto modelToWorld =
        glm::scale(sl::Mat4f{1.0f}, sl::Vec3f{0.5f, 0.5f, 1.0f});
    auto transformedRequest = request;
    transformedRequest.scene.drawGroups.front().parameters.back() =
        sl::ShaderParameterBlock::fromValue("transform", modelToWorld);
    transformedRequest.views.front().parameters.front() =
        sl::ShaderParameterBlock::fromValue(
            "view", sl::CameraMatrices{.worldToView = translation}
        );
    auto* transformedCommands = context.commandQueue().commandBuffer();
    auto* transformedEncoder = transformedCommands->renderCommandEncoder(pass);
    ASSERT_NE(transformedEncoder, nullptr);
    {
        sl::MetalRenderPassEncoder encoder{
            resources, transformedEncoder, *pass
        };
        ASSERT_TRUE(encoder.setPipeline(*pipeline));
        ASSERT_TRUE(encoder.setVertexBuffer({.handle = *triangle}));
        const auto blocks = sl::combineShaderParameterBlocks(
            transformedRequest.scene.drawGroups.front().parameters,
            transformedRequest.views.front().parameters
        );
        const auto r = encoder.setShaderParameters(
            blocks, transformedRequest.scene.drawGroups.front().sampledResources
        );
        ASSERT_TRUE(r) << r.error().message();
        ASSERT_TRUE(encoder.draw(3));
    }
    transformedCommands->commit();
    transformedCommands->waitUntilCompleted();
    ASSERT_EQ(transformedCommands->status(), MTL::CommandBufferStatusCompleted);
    target->getBytes(pixels.data(), 16, MTL::Region(0, 0, 4, 4), 0);
    const auto alphaAt = [&](size_t x, size_t y) {
        return pixels[(y * image->width + x) * sl::rgba8BytesPerPixel + 3];
    };
    EXPECT_EQ(alphaAt(1, 1), 0);
    EXPECT_EQ(alphaAt(2, 1), 255);
    EXPECT_EQ(alphaAt(2, 3), 0);

    resources.destroyTexture(*texture);
    resources.destroySampler(*sampler);
    EXPECT_FALSE(resources.validateResources(usage));
    auto replacement = resources.createTexture(*image);
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->id, texture->id);
    EXPECT_NE(replacement->generation, texture->generation);
    EXPECT_EQ(resources.getTexture(*texture), nullptr);
    auto replacementSampler = resources.createSampler({});
    ASSERT_TRUE(replacementSampler);
    EXPECT_EQ(replacementSampler->id, sampler->id);
    EXPECT_NE(replacementSampler->generation, sampler->generation);
    EXPECT_EQ(resources.getSampler(*sampler), nullptr);
}

TEST(MetalTextures, DecodesSrgbBeforeFilteringAndPreservesAlpha) {
    using namespace sl;
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    MetalContext context;
    MetalResourcePool resources{{}, context};

    const char* source = R"(
        #include <metal_stdlib>
        using namespace metal;
        struct VertexInput { float2 position [[attribute(0)]]; };
        struct VertexOutput { float4 position [[position]]; };
        struct Resources {
            array<texture2d<float>, 2> textures;
            array<sampler, 1> samplers;
        };

        vertex VertexOutput vertexMain(VertexInput input [[stage_in]]) {
            return {float4(input.position, 0, 1)};
        }
        fragment float4 fragmentMain(VertexOutput input [[stage_in]],
            constant Resources& resources [[buffer(0)]],
            constant uint4& draw [[buffer(1)]]) {
            if (input.position.x >= 3.0) {
                return resources.textures[draw.z].sample(
                    resources.samplers[draw.y], float2(0.5)
                ) * float4(0.25, 0.5, 0.75, 1.0);
            }
            // Pixel 0 samples the gray texel. Pixel 1 straddles black and white.
            // Pixel 2 samples the first texel of the second image row.
            float u = input.position.x < 1.0 || input.position.x >= 2.0 ? 0.125 : 0.5;
            float v = input.position.x >= 2.0 ? 0.75 : 0.25;
            return resources.textures[draw.x].sample(
                resources.samplers[draw.y], float2(u, v)
            );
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
    const ShaderDescription shader{
        .entryPoints =
            {{ShaderStage::vertex, "vertexMain"},
             {ShaderStage::fragment, "fragmentMain"}},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
        .uniforms = {{1, sizeof(Vec4u), "draw"}},
        .resourceTables = {
            {"resources",
             0,
             24,
             {{ShaderResourceKind::colorTexture, 2, 0, 8, 0},
              {ShaderResourceKind::sampler, 1, 16, 8, 0}}}
        },
    };
    const auto pipeline = test::createColorPipeline(resources, library, shader);
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle);
    const auto sampler =
        resources.createSampler({.filter = TextureFilter::linear});
    ASSERT_TRUE(sampler);
    const auto white = resources.createTexture({
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba8unormSrgb,
        .pixels = {255, 255, 255, 255},
    });
    ASSERT_TRUE(white);
    auto image = ImageLoader::decode(
        test::baseColorPng, ImageFormat::png, test::baseColorPngPixels.size()
    );
    ASSERT_TRUE(image) << image.error().message();

    constexpr u32 width = 4;
    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, width, 1, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    auto target = NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(target);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setTexture(target.get());
    color->setStoreAction(MTL::StoreActionStore);

    const std::array cases{
        std::tuple{TextureFormat::rgba8unorm, 128, std::array{220, 30, 8}},
        std::tuple{TextureFormat::rgba8unormSrgb, 55, std::array{183, 3, 1}},
    };
    for (const auto& [format, expectedGray, expectedSecondRow] : cases) {
        SCOPED_TRACE(expectedGray);
        image->format = format;
        const auto texture = resources.createTexture(*image);
        ASSERT_TRUE(texture) << texture.error().message();
        const std::array blocks{ShaderParameterBlock::fromValue(
            "draw", Vec4u{texture->id, sampler->id, white->id, 0}
        )};

        auto* commands = context.commandQueue().commandBuffer();
        auto* native = commands->renderCommandEncoder(pass);
        ASSERT_NE(native, nullptr);
        {
            MetalRenderPassEncoder encoder{resources, native, *pass};
            ASSERT_TRUE(encoder.setPipeline(*pipeline));
            ASSERT_TRUE(encoder.setVertexBuffer({.handle = *triangle}));
            const auto r = encoder.setShaderParameters(
                blocks, {.textures = {*texture, *white}, .samplers = {*sampler}}
            );
            ASSERT_TRUE(r) << r.error().message();
            ASSERT_TRUE(encoder.draw(3));
        }
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

        std::array<Byte, width * rgba8BytesPerPixel> pixels;
        target->getBytes(
            pixels.data(), pixels.size(), MTL::Region(0, 0, width, 1), 0
        );
        constexpr std::array expectedFactor{191, 128, 64};
        for (u32 channel = 0; channel < 3; ++channel) {
            EXPECT_NEAR(pixels[channel], expectedGray, 1);
            EXPECT_NEAR(pixels[rgba8BytesPerPixel + channel], 128, 1);
            EXPECT_NEAR(
                pixels[2 * rgba8BytesPerPixel + channel],
                expectedSecondRow[channel], 1
            );
            EXPECT_NEAR(
                pixels[3 * rgba8BytesPerPixel + channel],
                expectedFactor[channel], 1
            );
        }
        EXPECT_EQ(pixels[3], 128);
        EXPECT_EQ(pixels[rgba8BytesPerPixel + 3], 128);
        EXPECT_EQ(pixels[2 * rgba8BytesPerPixel + 3], 50);
        EXPECT_EQ(pixels[3 * rgba8BytesPerPixel + 3], 255);
        resources.destroyTexture(*texture);
    }
}

TEST(MetalParameters, RebindsEqualSizeBlocksWhenSwitchingPrograms) {
    using namespace sl;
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
        fragment float4 firstMain(constant float4& color [[buffer(0)]]) {
            return color;
        }
        fragment float4 secondMain(constant float4& color [[buffer(1)]]) {
            return color;
        }
    )";
    NS::Error* error = nullptr;
    const auto library = NS::TransferPtr(context.device().newLibrary(
        NS::String::string(source, NS::UTF8StringEncoding), nullptr, &error
    ));
    ASSERT_TRUE(library) << parseMetalError(error);
    ShaderDescription shader{
        .entryPoints =
            {{ShaderStage::vertex, "vertexMain"},
             {ShaderStage::fragment, "firstMain"}},
        .vertexInputs = ShaderVertexInputs{{0, ValueType::f32_2x1}},
        .uniforms = {{0, sizeof(Vec4f), "color"}},
    };
    const auto first = test::createColorPipeline(resources, library, shader);
    ASSERT_TRUE(first) << first.error().message();
    shader.entryPoints.at(ShaderStage::fragment) = "secondMain";
    shader.uniforms.front().binding = 1;
    const auto second = test::createColorPipeline(resources, library, shader);
    ASSERT_TRUE(second) << second.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle);

    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, 3, 1, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    const auto target =
        NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(target);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setTexture(target.get());
    color->setLoadAction(MTL::LoadActionClear);
    color->setStoreAction(MTL::StoreActionStore);
    auto* commands = context.commandQueue().commandBuffer();
    auto* native = commands->renderCommandEncoder(pass);
    ASSERT_NE(native, nullptr);
    {
        MetalRenderPassEncoder encoder{resources, native, *pass};
        EXPECT_FALSE(encoder.setShaderParameters({}, {}));
        EXPECT_FALSE(encoder.draw(3));
        ASSERT_TRUE(encoder.setVertexBuffer({.handle = *triangle}));
        const std::array pipelines{*first, *second, *first};
        const std::array colors{
            Vec4f{1, 0, 0, 1}, Vec4f{0, 1, 0, 1}, Vec4f{0, 0, 1, 1}
        };
        for (size_t i = 0; i < pipelines.size(); ++i) {
            ASSERT_TRUE(encoder.setPipeline(pipelines[i]));
            EXPECT_FALSE(encoder.draw(3));
            const std::array blocks{
                ShaderParameterBlock::fromValue("color", colors[i])
            };
            const auto r = encoder.setShaderParameters(blocks, {});
            ASSERT_TRUE(r) << r.error().message();
            ASSERT_TRUE(encoder.setPipeline(pipelines[i]));
            native->setScissorRect({i, 0, 1, 1});
            ASSERT_TRUE(encoder.draw(3));
        }
        EXPECT_FALSE(encoder.setShaderParameters({}, {}));
        EXPECT_FALSE(encoder.draw(3));
    }
    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
    std::array<Byte, 12> pixels;
    target->getBytes(pixels.data(), pixels.size(), MTL::Region(0, 0, 3, 1), 0);
    EXPECT_EQ(
        pixels,
        (std::array<Byte, 12>{0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255})
    );
}

TEST(MetalTextures, LightsScaledNormalsInWorldSpaceAndKeepsUnlitCubeUnlit) {
    using namespace sl;
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    const kc::FileSystem filesystem;
    const bool shadersCompiled = filesystem.isFile(STARLIGHT_SIMPLE_SHADER) &&
                                 filesystem.isFile(STARLIGHT_UNLIT_SHADER);
    if (not shadersCompiled) {
        GTEST_SKIP()
            << "Compile assets/shaders to exercise directional lighting";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto lit =
        ShaderLoader::loadShaderDescription(STARLIGHT_SIMPLE_SHADER);
    const auto unlit =
        ShaderLoader::loadShaderDescription(STARLIGHT_UNLIT_SHADER);
    ASSERT_TRUE(lit) << lit.error().message();
    ASSERT_TRUE(unlit) << unlit.error().message();
    auto cube = ProceduralGeometry::cube();
    const auto createPipeline =
        [&](const ShaderDescription& shader) -> Result<GraphicsPipelineHandle> {
        const auto handle = resources.createShader(shader);
        if (not handle) {
            return Error::unexpected(handle.error());
        }
        return resources.createGraphicsPipeline({
            .attachmentFormats =
                {
                    .color = TextureFormat::bgra8unorm,
                    .depth = DepthFormat::depth32float,
                },
            .shader = *handle,
            .vertexLayout = cube.vertexLayout,
            .depth = {
                .compare = DepthCompare::less,
                .writeEnabled = true,
            },
        });
    };
    const auto litPipeline = createPipeline(*lit);
    const auto unlitPipeline = createPipeline(*unlit);
    ASSERT_TRUE(litPipeline) << litPipeline.error().message();
    ASSERT_TRUE(unlitPipeline) << unlitPipeline.error().message();
    const auto vertices = resources.createBuffer({
        .usage = DeviceBufferUsage::vertexBuffer,
        .bytes = std::move(cube.vertexData),
    });
    const auto indices = resources.createBuffer({
        .usage = DeviceBufferUsage::indexBuffer,
        .bytes = std::move(cube.indexData),
    });
    const auto texture = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 255, 255, 255}}
    );
    const auto sampler = resources.createSampler({});
    ASSERT_TRUE(vertices);
    ASSERT_TRUE(indices);
    ASSERT_TRUE(texture);
    ASSERT_TRUE(sampler);

    constexpr size_t width = 16;
    constexpr size_t height = 8;
    const auto depth =
        resources.createDepthTexture({.width = width, .height = height});
    ASSERT_TRUE(depth);
    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, width, height, false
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
    auto* depthTarget = pass->depthAttachment();
    depthTarget->setTexture(resources.getTexture(*depth));
    depthTarget->setLoadAction(MTL::LoadActionClear);
    depthTarget->setClearDepth(1.0);
    depthTarget->setStoreAction(MTL::StoreActionDontCare);
    const ShaderResourceDependencies sampledResources{
        .textures = {*texture}, .samplers = {*sampler}
    };
    const std::array<u32, 4> slots{texture->id, sampler->id, 0, 0};
    const Mat4f identity{1.0f};
    const auto orbit = glm::translate(identity, Vec3f{0, 0, 0.5f}) *
                       glm::rotate(identity, 0.55f, Vec3f{0, 1, 0}) *
                       glm::translate(identity, Vec3f{0, 0, -0.5f});
    struct LightingCase {
        Mat4f worldToView;
        std::vector<DirectionalLightRef> lights;
        u8 expectedRed;
        Mat4f litLinearTransform = glm::scale(Mat4f{1.0f}, Vec3f{0.4f});
    };
    const auto frontLight = std::make_shared<const DirectionalLight>(
        DirectionalLight{.directionTo = {0, 0, -2}, .intensity = 0.75f}
    );
    const auto backLight = std::make_shared<const DirectionalLight>(
        DirectionalLight{.directionTo = {0, 0, 1}, .intensity = 0.75f}
    );
    constexpr f32 angle = 0.5f;
    const Vec3f nonuniformScale{0.6f, 0.4f, 0.2f};
    const auto slantedTransform = glm::scale(identity, nonuniformScale) *
                                  glm::rotate(identity, angle, Vec3f{0, 1, 0});
    const Vec3f slantedNormal{-std::sin(angle), 0, -std::cos(angle)};
    const auto slantedLight =
        std::make_shared<const DirectionalLight>(DirectionalLight{
            .directionTo = slantedNormal / nonuniformScale, .intensity = 0.75f
        });
    const std::array lightingCases{
        LightingCase{identity, {frontLight}, 255},
        LightingCase{orbit, {frontLight}, 255},
        LightingCase{orbit, {}, 64},
        LightingCase{orbit, {backLight}, 64},
        LightingCase{identity, {slantedLight}, 255, slantedTransform},
    };
    const auto makeItem =
        [&](f32 x, Vec4f baseColor,
            const Mat4f& linearTransform) -> Result<DrawGroup> {
        const auto transform = TransformParameters::fromModelToWorld(
            glm::translate(identity, Vec3f{x, 0.0f, 0.5f}) * linearTransform
        );
        if (not transform) {
            return Error::unexpected(transform.error());
        }
        return DrawGroup{
            .parameters = {
                ShaderParameterBlock::fromValue("draw", slots),
                ShaderParameterBlock::fromValue("baseColor", baseColor),
                ShaderParameterBlock::fromValue("transform", *transform),
            },
        };
    };
    const auto unlitItem =
        makeItem(0.5f, {0, 0, 1, 1}, glm::scale(identity, Vec3f{0.4f}));
    ASSERT_TRUE(unlitItem);
    for (const auto& test : lightingCases) {
        const auto litItem =
            makeItem(-0.5f, {1, 0, 0, 1}, test.litLinearTransform);
        ASSERT_TRUE(litItem);
        const auto frame = ForwardRenderPath{}.prepare(
            {
                .scene =
                    {.drawGroups = {*litItem, *unlitItem},
                     .directionalLights = test.lights},
                .views =
                    {{.camera =
                          CameraMatrices{.worldToView = test.worldToView}}},
            },
            {}
        );
        ASSERT_TRUE(frame) << frame.error().message();
        ASSERT_EQ(frame->passes.size(), 1);

        auto* commands = context.commandQueue().commandBuffer();
        auto* native = commands->renderCommandEncoder(pass);
        ASSERT_NE(native, nullptr);
        {
            MetalRenderPassEncoder encoder{resources, native, *pass, *depth};
            ASSERT_TRUE(encoder.setVertexBuffer({.handle = *vertices}));
            ASSERT_TRUE(encoder.setIndexBuffer({.handle = *indices}));
            const auto draw = [&](GraphicsPipelineHandle pipeline,
                                  const ShaderDescription& shader,
                                  const DrawGroup& item) {
                ASSERT_TRUE(encoder.setPipeline(pipeline));
                const auto parameters = DrawParameters::select(
                    shader, item, frame->passes.front().parameters
                );
                const auto r =
                    encoder.setShaderParameters(parameters, sampledResources);
                ASSERT_TRUE(r) << r.error().message();
                ASSERT_TRUE(
                    encoder.drawIndexed({.indexCount = cube.indexCount})
                );
            };
            const auto& draws =
                frame->passes.front().drawLists.front().draws->groups;
            draw(*litPipeline, *lit, draws[0]);
            draw(*unlitPipeline, *unlit, draws[1]);
        }
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
        std::array<Byte, width * height * rgba8BytesPerPixel> pixels;
        target->getBytes(
            pixels.data(), width * rgba8BytesPerPixel,
            MTL::Region(0, 0, width, height), 0
        );
        const auto left =
            (width * (height / 2) + width / 4) * rgba8BytesPerPixel;
        const auto right = left + (width / 2) * rgba8BytesPerPixel;
        EXPECT_NEAR(pixels[left + 2], test.expectedRed, 1);
        EXPECT_EQ(pixels[left], 0);
        EXPECT_EQ(pixels[right], 255);
        EXPECT_EQ(pixels[right + 2], 0);
    }
}

}  // namespace
