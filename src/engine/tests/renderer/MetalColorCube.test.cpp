#include <gtest/gtest.h>

#include <algorithm>
#include <glm/gtc/packing.hpp>
#include <kcore/io/FileSystem.hh>

#include "MetalTestPipeline.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"

namespace {

TEST(MetalColorCube, SamplesEveryHdrFaceWithPinnedTexelOrientation) {
    using namespace sl;
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_INDEXED_COLOR_CUBE_SHADER)) {
        GTEST_SKIP() << "Compile the indexed color cube shader";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    constexpr u32 edge = 2;
    constexpr u32 width = cubeFaceCount * edge;
    constexpr u32 height = edge;
    std::array<u64, width * height> facePixels{};
    std::array<u64, width * height> expected{};
    for (u32 face = 0; face < cubeFaceCount; ++face) {
        for (u32 y = 0; y < edge; ++y) {
            for (u32 x = 0; x < edge; ++x) {
                const auto pixel = glm::packHalf4x16(
                    Vec4f{f32(face + 1), f32(x) * 0.25f, f32(y) * 0.5f, 1.0f}
                );
                facePixels[(face * edge + y) * edge + x] = pixel;
                expected[y * width + face * edge + x] = pixel;
            }
        }
    }
    static_assert(
        sizeof(facePixels) == width * height * rgba16floatBytesPerPixel
    );
    TextureUploadData upload{
        .width = edge,
        .height = edge,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(sizeof(facePixels)),
        .shape = TextureShape::cube,
    };
    std::memcpy(upload.pixels.data(), facePixels.data(), sizeof(facePixels));
    const auto flat = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 0, 0, 255}}
    );
    ASSERT_TRUE(flat) << flat.error().message();
    const auto cube = resources.createTexture(upload);
    ASSERT_TRUE(cube) << cube.error().message();
    const auto unusedSampler = resources.createSampler({});
    ASSERT_TRUE(unusedSampler);
    const auto sampler = resources.createSampler({
        .filter = TextureFilter::nearest,
        .addressMode = TextureAddressMode::clampToEdge,
    });
    ASSERT_TRUE(sampler) << sampler.error().message();
    ASSERT_EQ(flat->id, 0);
    ASSERT_EQ(cube->id, 1);
    ASSERT_EQ(sampler->id, 1);
    EXPECT_EQ(
        resources.sampledTextureKind(*flat), ShaderResourceKind::colorTexture
    );
    EXPECT_EQ(
        resources.sampledTextureKind(*cube), ShaderResourceKind::colorCube
    );

    const auto shader = ShaderLoader::loadShaderDescription(
        STARLIGHT_INDEXED_COLOR_CUBE_SHADER
    );
    ASSERT_TRUE(shader) << shader.error().message();
    ASSERT_EQ(shader->resourceTables.size(), 1);
    EXPECT_TRUE(
        std::ranges::contains(
            shader->resourceTables.front().arrays,
            ShaderResourceKind::colorCube, &ShaderResourceArray::kind
        )
    );
    const auto program = resources.createShader(*shader);
    ASSERT_TRUE(program) << program.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::rgba16float},
        .shader = *program,
        .vertexLayout = test::fullscreenTriangleLayout(),
    });
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    const auto triangle = test::uploadFullscreenTriangle(resources);
    ASSERT_TRUE(triangle) << triangle.error().message();

    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA16Float, width, height, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    const auto target =
        NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(target);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setTexture(target.get());
    color->setStoreAction(MTL::StoreActionStore);

    const auto block = ShaderParameterBlock::fromValue(
        "draw", Vec4u{flat->id, cube->id, sampler->id, 0}
    );
    const ShaderResourceDependencies dependencies{
        .textures = {*flat, *cube}, .samplers = {*sampler}
    };
    auto* commands = context.commandQueue().commandBuffer();
    ASSERT_NE(commands, nullptr);
    auto* native = commands->renderCommandEncoder(pass);
    ASSERT_NE(native, nullptr);
    {
        MetalRenderPassEncoder encoder{resources, native, *pass};
        ASSERT_TRUE(encoder.setPipeline(*pipeline));
        ASSERT_TRUE(encoder.setVertexBuffer({.handle = *triangle}));
        const auto r =
            encoder.setShaderParameters(std::span{&block, 1}, dependencies);
        ASSERT_TRUE(r) << r.error().message();
        ASSERT_TRUE(encoder.draw(3));
    }
    commands->commit();
    commands->waitUntilCompleted();
    ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);
    std::array<u64, width * height> actual{};
    target->getBytes(
        actual.data(), width * rgba16floatBytesPerPixel,
        MTL::Region(0, 0, width, height), 0
    );
    EXPECT_EQ(actual, expected);

    resources.destroyTexture(*cube);
    const auto replacement = resources.createTexture(upload);
    ASSERT_TRUE(replacement) << replacement.error().message();
    EXPECT_EQ(replacement->id, cube->id);
    EXPECT_NE(replacement->generation, cube->generation);
    EXPECT_FALSE(resources.sampledTextureKind(*cube));
    EXPECT_FALSE(resources.validateResources(dependencies));
}

}  // namespace
