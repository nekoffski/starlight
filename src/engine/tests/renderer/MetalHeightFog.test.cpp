#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/packing.hpp>
#include <kcore/io/FileSystem.hh>
#include <span>
#include <vector>

#include "MetalReadbackRecorder.hh"
#include "MetalTestPipeline.hh"
#include "PassSequence.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"
#include "starlight/renderer/postprocess/HeightFog.hh"

namespace {

using namespace sl;

constexpr u32 width = 3;
constexpr u32 height = 3;
constexpr f32 nearPlane = 1.0f;
constexpr f32 farPlane = 32.0f;

constexpr f32 projectedDepth(f32 eyeDistance) {
    return farPlane * (eyeDistance - nearPlane) /
           ((farPlane - nearPlane) * eyeDistance);
}

// Integrate independently of the shader's analytic solution.
f64 referenceTransmission(
    const HeightFogSettings& fog, f32 eyeHeight, const Vec3d& displacement
) {
    constexpr u32 steps = 512;
    f64 sum = 0;
    for (u32 i = 0; i < steps; ++i) {
        const auto altitude = eyeHeight + displacement.y * (i + 0.5) / steps;
        const auto above = std::max(altitude - fog.baseHeight, 0.0);
        sum += std::exp(-fog.heightFalloff * above);
    }
    const auto distance = glm::length(displacement);
    return std::exp(-fog.density * distance * sum / steps);
}

struct FogDraw {
    ShaderHandle shader;
    GraphicsPipelineHandle pipeline;
    DeviceBufferHandle vertices;
};

void checkFog(
    MetalContext& context, MetalResourcePool& resources, const FogDraw& draw,
    f32 eyeHeight, f32 clearDepth
) {
    SCOPED_TRACE(::testing::Message() << eyeHeight << ", " << clearDepth);
    FramePlan frame{
        .depthTextures = {{.width = width, .height = height}},
        .colorTextures = {{.width = width, .height = height}},
    };
    const CameraMatrices camera{
        .worldToView = glm::translate(Mat4f{1}, Vec3f{0, -eyeHeight, 0}),
        .viewToClip = glm::perspectiveRH_ZO(
            glm::half_pi<f32>(), 1.0f, nearPlane, farPlane
        ),
    };
    const HeightFogSettings fog{
        .shader = draw.shader,
        .color = {0, 2, 0},
        .density = 0.2f,
        .baseHeight = 1.0f,
        .heightFalloff = 0.5f,
        .maxDistance = 8.0f,
    };
    const auto result = HeightFog::append(
        frame,
        {
            .color = {0},
            .depth = {0},
            .camera = camera,
            .fullscreenTriangle = {1, 1},
        },
        fog
    );
    ASSERT_TRUE(result) << result.error().message();

    test::PassSequence graph;
    graph.addRenderPass(
        {
            .colorAttachments =
                {{.target = FrameColorId{0},
                  .loadOp = LoadOp::clear,
                  .clearColor = {1, 0, 0, 0.5f}}},
            .depthAttachment =
                PassDepth{
                    .target = Depth2D{FrameDepthId{0}}, .clearDepth = clearDepth
                },
        },
        [](RenderPassEncoder&,
           std::span<const FrameTextureBinding>) -> Result<void> { return {}; }
    );

    // Route the actual effect directly to the shared HDR readback attachment.
    auto& fogPass = frame.passes.front();
    fogPass.description.colorAttachments.front().target = SurfaceHandle{0};
    const auto& group = fogPass.drawLists.front().draws->groups.front();
    const auto encodeFog = [&draw, &group](
                               RenderPassEncoder& encoder,
                               std::span<const FrameTextureBinding> bindings
                           ) -> Result<void> {
        if (const auto r = encoder.setPipeline(draw.pipeline); not r) {
            return r;
        }
        if (const auto r = encoder.setVertexBuffer({.handle = draw.vertices});
            not r) {
            return r;
        }

        auto blocks = group.parameters;
        ShaderResourceDependencies dependencies;
        for (const auto& binding : bindings) {
            blocks.push_back(textureParameter(binding));
            dependencies.textures.push_back(binding.texture);
        }
        if (const auto r = encoder.setShaderParameters(blocks, dependencies);
            not r) {
            return r;
        }
        return encoder.draw(3);
    };
    graph.addRenderPass(fogPass.description, encodeFog);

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
    const auto r =
        graph.record(readback, frame.depthTextures, frame.colorTextures);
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

    const auto eyeDistance =
        nearPlane * farPlane /
        (farPlane - (farPlane - nearPlane) * static_cast<f64>(clearDepth));
    for (u32 y = 0; y < height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            SCOPED_TRACE(::testing::Message() << x << "," << y);
            const Vec3d ray{
                (2.0 * x + 1) / width - 1, 1 - (2.0 * y + 1) / height, -1
            };
            const auto distance =
                std::min<f64>(glm::length(ray) * eyeDistance, fog.maxDistance);
            const auto displacement = glm::normalize(ray) * distance;
            const auto transmission =
                referenceTransmission(fog, eyeHeight, displacement);
            const auto& pixel = pixels[y * width + x];
            EXPECT_NEAR(glm::unpackHalf1x16(pixel[0]), transmission, 0.002);
            EXPECT_NEAR(
                glm::unpackHalf1x16(pixel[1]), 2 * (1 - transmission), 0.003
            );
            EXPECT_FLOAT_EQ(glm::unpackHalf1x16(pixel[3]), 0.5f);
        }
    }
}

TEST(MetalHeightFog, IntegratesToGeometryAndCapsSkyAlongTheSameRay) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto device = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not device || not device->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }

    const kc::FileSystem files;
    if (not files.isFile(STARLIGHT_HEIGHT_FOG_SHADER)) {
        GTEST_SKIP() << "Compile the height fog shader";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto vertices = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(vertices) << vertices.error().message();
    const auto description =
        ShaderLoader::loadShaderDescription(STARLIGHT_HEIGHT_FOG_SHADER);
    ASSERT_TRUE(description) << description.error().message();
    const auto shader = resources.createShader(*description);
    ASSERT_TRUE(shader) << shader.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::rgba16float},
        .shader = *shader,
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    const FogDraw draw{
        .shader = *shader, .pipeline = *pipeline, .vertices = *vertices
    };

    constexpr std::array depths{
        projectedDepth(nearPlane),
        projectedDepth(4.0f),
        projectedDepth(16.0f),
        1.0f,  // Clear sky.
    };
    for (const auto eye : {0.0f, 3.0f}) {
        for (const auto depth : depths) {
            checkFog(context, resources, draw, eye, depth);
        }
    }
}

}  // namespace
