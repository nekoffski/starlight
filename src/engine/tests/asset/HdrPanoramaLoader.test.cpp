#include "starlight/asset/loaders/HdrPanoramaLoader.hh"

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <numbers>
#include <string_view>

using namespace sl;

namespace {

Bytes hdrFile(std::string_view dimensions) {
    constexpr std::string_view header =
        "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n";
    Bytes bytes(header.begin(), header.end());
    bytes.insert(bytes.end(), dimensions.begin(), dimensions.end());
    return bytes;
}

Bytes rlePanorama() {
    auto bytes = hdrFile("-Y 4 +X 8\n");
    constexpr std::array<Byte, 8> red{10, 20, 30, 40, 50, 60, 70, 100};
    for (const Byte green : {10, 20, 30, 40}) {
        bytes.insert(bytes.end(), {2, 2, 0, 8, 8});
        bytes.append_range(red);
        bytes.insert(bytes.end(), {136, green, 136, 0, 136, 136});
    }
    return bytes;
}

glm::vec4 sample(
    const TextureUploadData& cube, CubeFace face, u32 x, u32 y, u32 level = 0
) {
    auto layout = *cube.layout();
    for (u32 mip = 0; mip < level; ++mip) {
        layout = layout.nextLevel();
    }
    const auto index = (layout.offset + u64(face) * layout.bytesPerSlice +
                        y * layout.bytesPerRow) /
                           rgba16floatBytesPerPixel +
                       x;
    u64 pixel = 0;
    std::memcpy(
        &pixel, cube.pixels.data() + index * sizeof(pixel), sizeof(pixel)
    );
    return glm::unpackHalf4x16(pixel);
}

}  // namespace

TEST(HdrPanoramaLoader, ProjectsWorldAxesAndWrapsThePanoramaSeam) {
    const auto bytes = rlePanorama();
    const auto cube = HdrPanoramaLoader::decode(bytes, 3);
    ASSERT_TRUE(cube) << cube.error().message();
    ASSERT_TRUE(cube->layout());
    EXPECT_EQ(cube->shape, TextureShape::cube);
    EXPECT_EQ(cube->format, TextureFormat::rgba16float);
    EXPECT_EQ(
        sample(*cube, CubeFace::positiveX, 1, 1), glm::vec4(65, 25, 0, 1)
    );
    EXPECT_EQ(
        sample(*cube, CubeFace::negativeX, 1, 1), glm::vec4(25, 25, 0, 1)
    );
    EXPECT_EQ(
        sample(*cube, CubeFace::positiveZ, 1, 1), glm::vec4(55, 25, 0, 1)
    );
    EXPECT_EQ(
        sample(*cube, CubeFace::negativeZ, 1, 1), glm::vec4(45, 25, 0, 1)
    );
    EXPECT_EQ(sample(*cube, CubeFace::positiveY, 1, 1).g, 10.0f);
    EXPECT_EQ(sample(*cube, CubeFace::negativeY, 1, 1).g, 40.0f);
    EXPECT_LT(sample(*cube, CubeFace::positiveX, 1, 0).g, 25.0f);
    EXPECT_GT(sample(*cube, CubeFace::positiveX, 1, 2).g, 25.0f);
    EXPECT_GT(sample(*cube, CubeFace::negativeZ, 0, 1).r, 45.0f);
    EXPECT_LT(sample(*cube, CubeFace::negativeZ, 2, 1).r, 45.0f);
}

TEST(HdrPanoramaLoader, PreservesHdrAndClampsToFiniteHalfRange) {
    auto bytes = hdrFile("-Y 1 +X 2\n");
    bytes.insert(bytes.end(), {255, 0, 0, 255, 0, 128, 0, 131});
    const auto cube = HdrPanoramaLoader::decode(bytes, 1);
    ASSERT_TRUE(cube) << cube.error().message();
    EXPECT_EQ(sample(*cube, CubeFace::positiveX, 0, 0), glm::vec4(0, 4, 0, 1));
    EXPECT_EQ(
        sample(*cube, CubeFace::negativeX, 0, 0), glm::vec4(65504, 0, 0, 1)
    );
    bytes.pop_back();
    EXPECT_FALSE(HdrPanoramaLoader::decode(bytes, 1));
}

TEST(HdrPanoramaLoader, RejectsInvalidLayoutsAndIncompletePackets) {
    const auto badAspect = hdrFile("-Y 3 +X 8\n");
    const auto badOrder = hdrFile("+Y 4 +X 8\n");
    const auto tooWide = hdrFile("-Y 4096 +X 8192\n");
    EXPECT_FALSE(HdrPanoramaLoader::decode(badAspect, 1));
    EXPECT_FALSE(HdrPanoramaLoader::decode(badOrder, 1));
    EXPECT_FALSE(HdrPanoramaLoader::decode(tooWide, 1));

    const auto valid = rlePanorama();
    EXPECT_FALSE(HdrPanoramaLoader::decode(valid, 0));
    EXPECT_FALSE(HdrPanoramaLoader::decode(valid, 1025));
    EXPECT_FALSE(
        HdrPanoramaLoader::decode(CBytesView{valid}.first(valid.size() - 1), 1)
    );

    auto broken = valid;
    const auto firstPacket = hdrFile("-Y 4 +X 8\n").size() + 4;
    broken[firstPacket] = 9;
    EXPECT_FALSE(HdrPanoramaLoader::decode(broken, 1));
    broken[firstPacket] = 0;
    EXPECT_FALSE(HdrPanoramaLoader::decode(broken, 1));
}

TEST(HdrPanoramaLoader, RejectsConflictingFormatDeclarations) {
    constexpr std::string_view header =
        "#?RADIANCE\n"
        "FORMAT=32-bit_rle_rgbe\n"
        "FORMAT=32-bit_rle_xyze\n\n"
        "-Y 1 +X 2\n";
    Bytes bytes(header.begin(), header.end());
    bytes.insert(bytes.end(), {128, 0, 0, 136, 0, 128, 0, 136});
    EXPECT_FALSE(HdrPanoramaLoader::decode(bytes, 1));
}

TEST(HdrPanoramaLoader, TinyUniformPanoramaHasDirectionIndependentIrradiance) {
    auto bytes = hdrFile("-Y 1 +X 2\n");
    bytes.insert(bytes.end(), {2, 4, 8, 136, 2, 4, 8, 136});
    const auto irradiance = HdrPanoramaLoader::decodeDiffuseIrradiance(bytes);
    ASSERT_TRUE(irradiance);

    for (const auto& direction :
         {glm::dvec3{1, 0, 0}, glm::dvec3{0, 1, 0}, glm::dvec3{0, 0, -1}}) {
        const auto basis = diffuseIrradianceBasis(direction);
        glm::dvec3 value{0.0};
        for (u32 i = 0; i < basis.size(); ++i) {
            value += glm::dvec3{irradiance->coefficients[i]} * basis[i];
        }
        EXPECT_NEAR(value.r, 2.0 * std::numbers::pi, 1e-5);
        EXPECT_NEAR(value.g, 4.0 * std::numbers::pi, 1e-5);
        EXPECT_NEAR(value.b, 8.0 * std::numbers::pi, 1e-5);
    }
}

TEST(HdrPanoramaLoader, KeepsTheLastLongitudeOfOddReducedLevels) {
    // The second reduction starts at 5x2. All energy is in the last column.
    auto bytes = hdrFile("-Y 5 +X 10\n");
    for (u32 row = 0; row < 5; ++row) {
        for (u32 column = 0; column < 10; ++column) {
            bytes.insert(bytes.end(), {Byte(column == 9 ? 16 : 0), 0, 0, 136});
        }
    }
    const auto cube =
        HdrPanoramaLoader::decode(bytes, 16, EnvironmentFilter::specular);
    ASSERT_TRUE(cube) << cube.error().message();
    ASSERT_TRUE(cube->layout());
    EXPECT_GT(
        sample(*cube, CubeFace::positiveZ, 0, 0, cube->mipLevels - 1).r, 1.0f
    );
}

TEST(HdrPanoramaLoader, FiltersSpecularRadianceAcrossCubeEdges) {
    auto bytes = hdrFile("-Y 4 +X 8\n");
    // Uniform HDR green plus a narrow red band on the -Z side of the +X seam.
    for (u32 y = 0; y < 4; ++y) {
        for (u32 x = 0; x < 8; ++x) {
            bytes.insert(bytes.end(), {Byte(x == 4 ? 64 : 0), 8, 0, 136});
        }
    }
    const auto cube =
        HdrPanoramaLoader::decode(bytes, 16, EnvironmentFilter::specular);
    ASSERT_TRUE(cube) << cube.error().message();
    ASSERT_TRUE(cube->layout());
    ASSERT_EQ(cube->mipLevels, 5u);
    for (u32 level = 0; level < cube->mipLevels; ++level) {
        for (u32 face = 0; face < cubeFaceCount; ++face) {
            EXPECT_FLOAT_EQ(sample(*cube, CubeFace(face), 0, 0, level).g, 8.0f);
        }
    }
    EXPECT_FLOAT_EQ(sample(*cube, CubeFace::positiveX, 8, 8).r, 0.0f);
    EXPECT_GT(sample(*cube, CubeFace::positiveX, 0, 0, 4).r, 0.5f);
    EXPECT_LT(
        sample(*cube, CubeFace::negativeZ, 0, 0, 4).r,
        sample(*cube, CubeFace::negativeZ, 4, 8).r
    );
}

TEST(HdrPanoramaLoader, BakesSkyboxWorldOrientation) {
    auto bytes = hdrFile("-Y 2 +X 4\n");
    // A red lobe straddles the panorama center, which faces world -Z.
    for (u32 row = 0; row < 2; ++row) {
        bytes.insert(
            bytes.end(), {0, 0, 0, 0, 64, 0, 0, 136, 64, 0, 0, 136, 0, 0, 0, 0}
        );
    }
    const auto irradiance = HdrPanoramaLoader::decodeDiffuseIrradiance(bytes);
    ASSERT_TRUE(irradiance);
    EXPECT_LT(irradiance->coefficients[2].r, -1.0f);
    EXPECT_NEAR(irradiance->coefficients[1].r, 0.0f, 1e-5);
    EXPECT_NEAR(irradiance->coefficients[3].r, 0.0f, 1e-5);

    bytes.pop_back();
    EXPECT_FALSE(HdrPanoramaLoader::decodeDiffuseIrradiance(bytes));
}

TEST(HdrPanoramaLoader, RejectsIrradianceOutsideFloatRange) {
    auto bytes = hdrFile("-Y 1 +X 2\n");
    bytes.insert(bytes.end(), {255, 0, 0, 255, 255, 0, 0, 255});
    EXPECT_FALSE(HdrPanoramaLoader::decodeDiffuseIrradiance(bytes));
}
