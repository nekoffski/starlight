#include <gtest/gtest.h>

#include <array>
#include <limits>
#include <string_view>

#include "RecordingDevice.hh"
#include "starlight/asset/Texture.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/Renderer.hh"

namespace {

using sl::test::BusyDevice;
using sl::test::RecordingDevice;

TEST(Checkerboard, AlternatesCellsWithOpaqueRgbaPixels) {
    auto image = sl::makeCheckerboard(4, 2);
    ASSERT_TRUE(image);
    EXPECT_EQ(image->pixels.size(), 64);
    EXPECT_EQ(image->pixels[0], sl::Byte(240));
    EXPECT_EQ(image->pixels[8], sl::Byte(32));
    EXPECT_EQ(image->pixels[32], sl::Byte(32));
    EXPECT_EQ(image->pixels[40], sl::Byte(240));
    for (size_t i = 3; i < image->pixels.size(); i += 4) {
        EXPECT_EQ(image->pixels[i], sl::Byte(255));
    }
    EXPECT_FALSE(sl::makeCheckerboard(0, 2));
    EXPECT_FALSE(sl::makeCheckerboard(4, 0));
    EXPECT_FALSE(sl::makeCheckerboard(16385, 1));
}

TEST(TextureUpload, ValidatesLinearHdrCubeLayout) {
    using namespace sl;
    constexpr u32 edge = 2;
    constexpr auto rowBytes = edge * rgba16floatBytesPerPixel;
    constexpr auto faceBytes = rowBytes * edge;
    const TextureUploadData cube{
        .width = edge,
        .height = edge,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(cubeFaceCount * faceBytes),
        .shape = TextureShape::cube,
    };
    const auto layout = cube.layout();
    ASSERT_TRUE(layout) << layout.error().message();
    EXPECT_EQ(layout->bytesPerRow, rowBytes);
    EXPECT_EQ(layout->bytesPerSlice, faceBytes);
    EXPECT_EQ(layout->sliceCount, cubeFaceCount);

    auto filtered = cube;
    filtered.mipLevels = 2;
    EXPECT_FALSE(filtered.layout());
    filtered.pixels.resize(
        cube.pixels.size() + cubeFaceCount * rgba16floatBytesPerPixel
    );
    const auto levels = filtered.layout();
    ASSERT_TRUE(levels);
    const auto last = levels->nextLevel();
    EXPECT_EQ(last.offset, cube.pixels.size());
    EXPECT_EQ(last.bytesPerSlice, rgba16floatBytesPerPixel);
    EXPECT_EQ(
        last.offset + last.bytesPerSlice * cubeFaceCount, filtered.pixels.size()
    );
    filtered.mipLevels = 3;
    EXPECT_FALSE(filtered.layout());
    filtered.mipLevels = 0;
    EXPECT_FALSE(filtered.layout());

    auto invalid = cube;
    invalid.height = 1;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.width = maxTextureDimension2D + 1;
    invalid.height = invalid.width;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.shape = TextureShape::texture2D;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.format = TextureFormat::rgba8unormSrgb;
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.pixels.resize((cubeFaceCount - 1) * faceBytes);
    EXPECT_FALSE(invalid.layout());
    invalid = cube;
    invalid.pixels.push_back(0);
    EXPECT_FALSE(invalid.layout());
}

TEST(TextureBindings, RejectsIncompatibleCubeRequirementsBeforeQueueing) {
    using namespace sl;
    BusyDevice device;
    Renderer renderer{{}, device};
    constexpr TextureHandle texture{1, 2};
    const ShaderResourceDependencies resources{.textures = {texture}};
    RenderRequest request{
        .views = {{.target = SurfaceHandle{0}}}, .resources = resources
    };
    auto& item = request.scene.drawGroups.emplace_back();
    item.shader = device.shader;
    item.textureRequirements = {{texture, ShaderResourceKind::colorCube}};
    const auto rejects = [&](std::string_view message) {
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    rejects("Texture kind requirement needs a declared draw dependency");

    item.sampledResources = resources;
    rejects("Sampled texture kind mismatch");

    device.textureKind = ShaderResourceKind::colorCube;
    rejects("Shader lacks sampled resource array");

    device.shaderDescription.resourceTables = {
        {.arrays = {{.kind = ShaderResourceKind::colorCube, .count = 1}}}
    };
    rejects("Sampled resource index exceeds shader array capacity");

    auto& arrays = device.shaderDescription.resourceTables.front().arrays;
    arrays.front().count = 2;
    request.resources.samplers.push_back(SamplerHandle{1});
    item.sampledResources.samplers = request.resources.samplers;
    rejects("Shader lacks sampled resource array");

    arrays.push_back({.kind = ShaderResourceKind::sampler, .count = 1});
    rejects("Sampled resource index exceeds shader array capacity");
}

TEST(TextureLifetime, DrainsAcceptedCubeDrawsAndWaitsBeforeRelease) {
    RecordingDevice device;
    device.busyAttempts = 2;
    device.textureKind = sl::ShaderResourceKind::colorCube;
    device.shaderDescription.resourceTables = {
        {.arrays = {{.kind = sl::ShaderResourceKind::colorCube, .count = 1}}}
    };
    sl::Renderer renderer{{}, device};
    constexpr sl::TextureHandle cube{0};
    const sl::ShaderResourceDependencies resources{.textures = {cube}};
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::DrawGroup item{
        .primitives = {{.primitive = *primitive}},
        .shader = device.shader,
        .sampledResources = resources,
        .textureRequirements = {{cube, sl::ShaderResourceKind::colorCube}},
    };
    const sl::RenderRequest request{
        .scene = {.drawGroups = {item}},
        .views = {{.target = {0}}},
        .resources = resources,
    };
    const auto accepted = renderer.submit(request);
    ASSERT_TRUE(accepted) << accepted.error().message();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_EQ(device.frame.indexedDraws, 0);
    renderer.destroyTexture(cube);
    EXPECT_EQ(
        device.events,
        (std::vector<std::string>{"busy", "busy", "submit", "idle", "destroy"})
    );
    EXPECT_EQ(device.frame.indexedDraws, 1);
    ASSERT_EQ(device.frame.sampledResources.size(), 1);
    EXPECT_EQ(
        device.frame.sampledResources.front().textures, resources.textures
    );
    EXPECT_FALSE(renderer.submit(request));
    renderer.destroySampler(sl::SamplerHandle{0});
    EXPECT_EQ(device.events.back(), "destroy sampler");
    EXPECT_EQ(device.events[device.events.size() - 2], "idle");
}

TEST(TextureLifetime, SamplerReleaseAlsoDrainsBeforeWaiting) {
    BusyDevice device;
    sl::Renderer renderer{{}, device};
    sl::RenderRequest request;
    request.resources.samplers = {sl::SamplerHandle{0}};
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    renderer.destroySampler(sl::SamplerHandle{0});
    EXPECT_EQ(
        device.events,
        (std::vector<std::string>{"busy", "submit", "idle", "destroy sampler"})
    );
}

}  // namespace
