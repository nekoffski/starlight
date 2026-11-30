#include "starlight/renderer/lighting/PointShadowProjection.hh"

#include <gtest/gtest.h>

#include <limits>

namespace {
using namespace sl;

constexpr f32 nearPlane = 0.5f;
constexpr f32 tolerance = 1e-5f;

TEST(PointShadowProjection, ProjectsAllSixAxesFromTheLightPosition) {
    const PointLight light{.position = {5.0f, -3.0f, 9.0f}, .range = 8.0f};
    const auto faces = PointShadowProjection::make(light, nearPlane);
    ASSERT_TRUE(faces) << faces.error().message();

    struct FaceAxis {
        CubeFace face;
        Vec3f direction;
    };
    const std::array axes{
        FaceAxis{CubeFace::positiveX, {1, 0, 0}},
        FaceAxis{CubeFace::negativeX, {-1, 0, 0}},
        FaceAxis{CubeFace::positiveY, {0, 1, 0}},
        FaceAxis{CubeFace::negativeY, {0, -1, 0}},
        FaceAxis{CubeFace::positiveZ, {0, 0, -1}},
        FaceAxis{CubeFace::negativeZ, {0, 0, 1}},
    };
    for (u64 i = 0; i < axes.size(); ++i) {
        const auto& [face, matrix] = (*faces)[i];
        const auto& axis = axes[i];
        EXPECT_EQ(face, axis.face);
        const auto atNear =
            matrix * Vec4f{light.position + axis.direction * nearPlane, 1.0f};
        const auto atFar =
            matrix * Vec4f{light.position + axis.direction * light.range, 1.0f};
        EXPECT_NEAR(atNear.x, 0.0f, tolerance);
        EXPECT_NEAR(atNear.y, 0.0f, tolerance);
        EXPECT_NEAR(atNear.z, 0.0f, tolerance);
        EXPECT_NEAR(atNear.w, nearPlane, tolerance);
        EXPECT_NEAR(atFar.z / atFar.w, 1.0f, tolerance);
        EXPECT_NEAR(atFar.w, light.range, tolerance);
    }
}

TEST(PointShadowProjection, KeepsTheFaceBasisAtLargeFiniteOffsets) {
    const PointLight light{.position = Vec3f{1e12f}, .range = 1e7f};
    const auto faces = PointShadowProjection::make(light, nearPlane);
    ASSERT_TRUE(faces) << faces.error().message();
    for (const auto& face : *faces) {
        EXPECT_TRUE(isFinite(face.worldToClip));
    }
}

TEST(PointShadowProjection, RejectsInvalidLightsAndClippingDistances) {
    constexpr f32 infinity = std::numeric_limits<f32>::infinity();
    constexpr f32 nan = std::numeric_limits<f32>::quiet_NaN();
    PointLight light{.range = 8.0f};
    for (const auto near : {0.0f, -1.0f, light.range, 10.0f, infinity, nan}) {
        EXPECT_FALSE(PointShadowProjection::make(light, near));
    }
    light.position.x = infinity;
    EXPECT_FALSE(PointShadowProjection::make(light, nearPlane));
    light.position = Vec3f{0.0f};
    light.range = infinity;
    EXPECT_FALSE(PointShadowProjection::make(light, nearPlane));
}

}  // namespace
