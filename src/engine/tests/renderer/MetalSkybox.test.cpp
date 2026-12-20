#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/packing.hpp>
#include <kcore/Pipeline.hh>
#include <kcore/io/FileSystem.hh>

#include "MetalTestPipeline.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"
#include "starlight/renderer/sky/SkyboxDrawBuilder.hh"

namespace {

TEST(MetalSkybox, SamplesWorldDirectionsAndFillsUntouchedPixels) {
    using namespace sl;
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    const kc::FileSystem files;
    if (not files.isFile(STARLIGHT_SKYBOX_SHADER) ||
        not files.isFile(STARLIGHT_TRIANGLE_SHADER)) {
        GTEST_SKIP() << "Compile the skybox and triangle shaders";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    std::array<u64, cubeFaceCount> facePixels{};
    for (u32 face = 0; face < facePixels.size(); ++face) {
        facePixels[face] = glm::packHalf4x16(Vec4f{f32(face + 1), 0, 0, 1});
    }
    TextureUploadData upload{
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(sizeof(facePixels)),
        .shape = TextureShape::cube,
    };
    std::memcpy(upload.pixels.data(), facePixels.data(), sizeof(facePixels));
    const auto cube = resources.createTexture(upload);
    ASSERT_TRUE(cube) << cube.error().message();
    const auto sampler = resources.createSampler({
        .addressMode = TextureAddressMode::clampToEdge,
    });
    ASSERT_TRUE(sampler) << sampler.error().message();
    const auto skyShader =
        ShaderLoader::loadShaderDescription(STARLIGHT_SKYBOX_SHADER);
    ASSERT_TRUE(skyShader) << skyShader.error().message();
    const auto opaqueShader =
        ShaderLoader::loadShaderDescription(STARLIGHT_TRIANGLE_SHADER);
    ASSERT_TRUE(opaqueShader) << opaqueShader.error().message();
    const auto skyProgram = resources.createShader(*skyShader);
    ASSERT_TRUE(skyProgram) << skyProgram.error().message();
    const auto opaqueProgram = resources.createShader(*opaqueShader);
    ASSERT_TRUE(opaqueProgram) << opaqueProgram.error().message();
    constexpr AttachmentFormats formats{
        .color = TextureFormat::rgba16float,
        .depth = DepthFormat::depth32float,
    };
    const auto skyPipeline = resources.createGraphicsPipeline({
        .attachmentFormats = formats,
        .shader = *skyProgram,
        .vertexLayout = test::fullscreenTriangleLayout(),
        .depth = {.compare = DepthCompare::equal},
    });
    ASSERT_TRUE(skyPipeline) << skyPipeline.error().message();
    const auto opaquePipeline = resources.createGraphicsPipeline({
        .attachmentFormats = formats,
        .shader = *opaqueProgram,
        .vertexLayout = test::fullscreenTriangleLayout(),
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
    });
    ASSERT_TRUE(opaquePipeline) << opaquePipeline.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle) << triangle.error().message();

    constexpr u32 width = 9;
    constexpr u32 height = 7;
    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA16Float, width, height, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    const auto target =
        NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(target);
    const auto depth =
        resources.createDepthTexture({.width = width, .height = height});
    ASSERT_TRUE(depth) << depth.error().message();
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
    const SkyboxBackground sky{
        .texture = *cube, .sampler = *sampler, .shader = *skyProgram
    };
    using Pixels = std::array<u64, width * height>;
    enum class Foreground { hidden, visible };
    const auto draw = [&](const CameraMatrices& camera,
                          Foreground foreground =
                              Foreground::hidden) -> Result<Pixels> {
        const auto item = SkyboxDrawBuilder::makeDraw(sky, camera, *skyShader);
        if (not item) {
            return Error::unexpected(item.error());
        }
        auto* commands = context.commandQueue().commandBuffer();
        auto* native =
            commands ? commands->renderCommandEncoder(pass) : nullptr;
        if (not native) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Could not open skybox readback pass"
            );
        }
        {
            MetalRenderPassEncoder encoder{resources, native, *pass, *depth};
            const auto renderTriangle =
                [&](GraphicsPipelineHandle pipeline,
                    std::span<const ShaderParameterBlock> parameters,
                    const ShaderResourceDependencies& dependencies) {
                    return kc::startPipeline([&] {
                               return encoder.setPipeline(pipeline);
                           })
                        .then([&] {
                            return encoder.setShaderParameters(
                                parameters, dependencies
                            );
                        })
                        .then([&] { return encoder.draw(3); })
                        .result();
                };
            if (const auto r = encoder.setVertexBuffer({.handle = *triangle});
                not r) {
                return Error::unexpected(r.error());
            }
            if (foreground == Foreground::visible) {
                const auto r = renderTriangle(*opaquePipeline, {}, {});
                if (not r) {
                    return Error::unexpected(r.error());
                }
            }
            const auto r = renderTriangle(
                *skyPipeline, item->parameters, item->sampledResources
            );
            if (not r) {
                return Error::unexpected(r.error());
            }
        }
        commands->commit();
        commands->waitUntilCompleted();
        if (commands->status() != MTL::CommandBufferStatusCompleted) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed, "Skybox readback failed"
            );
        }
        Pixels pixels{};
        target->getBytes(
            pixels.data(), width * rgba16floatBytesPerPixel,
            MTL::Region(0, 0, width, height), 0
        );
        return pixels;
    };

    constexpr u32 center = width * (height / 2) + width / 2;
    constexpr u32 rightEdge = width * (height / 2) + width - 1;
    const CameraMatrices perspective{
        .viewToClip = glm::perspectiveRH_ZO(
            glm::radians(90.0f), f32(width) / f32(height), 0.1f, 50.0f
        ),
    };
    const auto base = draw(perspective);
    ASSERT_TRUE(base) << base.error().message();
    EXPECT_EQ((*base)[center], facePixels[u32(CubeFace::negativeZ)]);
    EXPECT_EQ((*base)[rightEdge], facePixels[u32(CubeFace::positiveX)]);

    auto camera = perspective;
    camera.worldToView = glm::translate(Mat4f{1.0f}, Vec3f{70, 5, -12});
    const auto moved = draw(camera);
    ASSERT_TRUE(moved) << moved.error().message();
    EXPECT_EQ(*moved, *base);

    camera.worldToView =
        glm::rotate(Mat4f{1.0f}, glm::radians(90.0f), Vec3f{0, 1, 0});
    const auto turned = draw(camera);
    ASSERT_TRUE(turned) << turned.error().message();
    EXPECT_EQ((*turned)[center], facePixels[u32(CubeFace::positiveX)]);

    camera = perspective;
    camera.viewToClip =
        glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 50.0f);
    const auto narrow = draw(camera);
    ASSERT_TRUE(narrow) << narrow.error().message();
    EXPECT_EQ((*narrow)[rightEdge], facePixels[u32(CubeFace::negativeZ)]);

    camera.viewToClip =
        glm::perspectiveRH_ZO(glm::radians(110.0f), 1.0f, 0.1f, 50.0f);
    const auto wide = draw(camera);
    ASSERT_TRUE(wide) << wide.error().message();
    EXPECT_EQ((*wide)[width / 2], facePixels[u32(CubeFace::positiveY)]);
    EXPECT_EQ(
        (*wide)[width * (height - 1) + width / 2],
        facePixels[u32(CubeFace::negativeY)]
    );

    camera.viewToClip = glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 50.0f);
    const auto orthographic = draw(camera);
    ASSERT_TRUE(orthographic) << orthographic.error().message();
    EXPECT_TRUE(std::ranges::all_of(*orthographic, [&](u64 pixel) {
        return pixel == facePixels[u32(CubeFace::negativeZ)];
    }));

    // At this projection offset two float32 unprojected positions round
    // to the same Z. The ray direction still points down the -Z axis.
    Mat4f clipToView{1.0f};
    clipToView[2].z = -1.0f;
    clipToView[3].z = -1e20f;
    camera.viewToClip = glm::inverse(clipToView);
    const auto distant = draw(camera);
    ASSERT_TRUE(distant) << distant.error().message();
    EXPECT_EQ(*distant, *orthographic);

    const auto occluded = draw(perspective, Foreground::visible);
    ASSERT_TRUE(occluded) << occluded.error().message();
    EXPECT_EQ((*occluded)[rightEdge], (*base)[rightEdge]);
    const auto object = glm::unpackHalf4x16((*occluded)[center]);
    EXPECT_NEAR(object.r, 0.5f, 0.01f);
    EXPECT_NEAR(object.g, 0.25f, 0.01f);
    EXPECT_NEAR(object.b, 0.25f, 0.01f);
}

}  // namespace
