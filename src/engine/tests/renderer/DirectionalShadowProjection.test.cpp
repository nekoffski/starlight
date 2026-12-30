#include "starlight/renderer/lighting/DirectionalShadowProjection.hh"

#include <gtest/gtest.h>

#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <limits>

namespace {

using namespace sl;

constexpr DirectionalShadowCoverage coverage{
    .shadowDistance = 4.0f, .casterReach = 2.0f
};
constexpr Vec3f directionTo{0.0f, 0.0f, 1.0f};
constexpr f32 tolerance = 1e-5f;

CameraMatrices perspectiveCamera() {
    return {
        .viewToClip =
            glm::perspectiveRH_ZO(glm::radians(90.0f), 2.0f, 0.5f, 20.0f)
    };
}

Vec3f project(const Mat4f& projection, const Vec3f& point) {
    const auto clip = projection * Vec4f{point, 1.0f};
    EXPECT_FLOAT_EQ(clip.w, 1.0f);
    return Vec3f{clip};
}

TEST(DirectionalShadowProjection, FitsTheTruncatedCameraFrustum) {
    const auto projection = DirectionalShadowProjection::fit(
        perspectiveCamera(), directionTo, coverage
    );
    ASSERT_TRUE(projection) << projection.error().message();
    for (const auto y : {-1.0f, 1.0f}) {
        for (const auto x : {-1.0f, 1.0f}) {
            const auto far = project(*projection, {x * 8.0f, y * 4.0f, -4.0f});
            EXPECT_NEAR(far.x, x, tolerance);
            EXPECT_NEAR(far.y, y, tolerance);
            EXPECT_NEAR(far.z, 1.0f, tolerance);
        }
    }
    EXPECT_GT(project(*projection, {0.0f, 0.0f, -4.5f}).z, 1.0f);

    const auto full = DirectionalShadowProjection::fit(
        perspectiveCamera(), directionTo, {.shadowDistance = 40.0f}
    );
    ASSERT_TRUE(full) << full.error().message();
    const auto far = project(*full, {40.0f, 20.0f, -20.0f});
    EXPECT_NEAR(far.x, 1.0f, tolerance);
    EXPECT_NEAR(far.y, 1.0f, tolerance);
    EXPECT_NEAR(far.z, 1.0f, tolerance);
}

TEST(DirectionalShadowProjection, ExtendsDepthForAnOffCameraCaster) {
    const auto camera = perspectiveCamera();
    const Vec3f receiver{0.0f, 0.0f, -1.0f};
    const Vec3f caster{0.0f, 0.0f, 1.0f};
    EXPECT_LT((camera.worldToClip() * Vec4f{caster, 1.0f}).w, 0.0f);

    const auto projection =
        DirectionalShadowProjection::fit(camera, directionTo, coverage);
    ASSERT_TRUE(projection) << projection.error().message();
    const auto receiverClip = project(*projection, receiver);
    const auto casterClip = project(*projection, caster);
    EXPECT_NEAR(casterClip.x, receiverClip.x, tolerance);
    EXPECT_NEAR(casterClip.y, receiverClip.y, tolerance);
    EXPECT_GE(casterClip.z, 0.0f);
    EXPECT_LT(casterClip.z, receiverClip.z);
    EXPECT_LT(project(*projection, {0.0f, 0.0f, 1.6f}).z, 0.0f);
}

TEST(DirectionalShadowProjection, TracksEachCameraWithAVerticalLight) {
    const auto first = perspectiveCamera();
    auto second = first;
    const Vec3f offset{20.0f, 5.0f, -10.0f};
    second.worldToView = glm::translate(Mat4f{1.0f}, -offset);

    for (const Vec3f light :
         {Vec3f{0.0f, 1.0f, 0.0f}, Vec3f{0.0f, 1.0f, 1e-5f}}) {
        const auto firstProjection =
            DirectionalShadowProjection::fit(first, light, coverage);
        ASSERT_TRUE(firstProjection) << firstProjection.error().message();
        const auto secondProjection =
            DirectionalShadowProjection::fit(second, light, coverage);
        ASSERT_TRUE(secondProjection) << secondProjection.error().message();

        const Vec3f point{1.0f, 1.0f, -2.0f};
        const auto firstClip = project(*firstProjection, point);
        const auto secondClip = project(*secondProjection, point + offset);
        EXPECT_NEAR(firstClip.x, secondClip.x, tolerance);
        EXPECT_NEAR(firstClip.y, secondClip.y, tolerance);
        EXPECT_NEAR(firstClip.z, secondClip.z, tolerance);
        EXPECT_GT(
            glm::length(project(*secondProjection, point) - firstClip), 1.0f
        );
    }
}

TEST(DirectionalShadowProjection, FitsAnOrthographicCamera) {
    const CameraMatrices camera{
        .viewToClip = glm::orthoRH_ZO(-3.0f, 1.0f, -1.0f, 2.0f, 0.0f, 8.0f)
    };
    const auto projection =
        DirectionalShadowProjection::fit(camera, directionTo, coverage);
    ASSERT_TRUE(projection) << projection.error().message();
    const auto corner = project(*projection, {-3.0f, 2.0f, -4.0f});
    EXPECT_NEAR(corner.x, -1.0f, tolerance);
    EXPECT_NEAR(corner.y, 1.0f, tolerance);
    EXPECT_NEAR(corner.z, 1.0f, tolerance);
}

constexpr Vec2f splits{0.25f, 0.5f};
constexpr u32 resolution = 1024;

TEST(DirectionalShadowProjection, CoversOverlapsAndUpstreamCasters) {
    const auto cascades = DirectionalShadowProjection::fitCascades(
        perspectiveCamera(), directionTo, coverage, splits, resolution
    );
    ASSERT_TRUE(cascades) << cascades.error().message();
    EXPECT_EQ(cascades->ends, Vec3f(1.375f, 2.25f, 4.0f));
    EXPECT_GT(cascades->matrices.front()[0].x, cascades->matrices.back()[0].x);

    f32 start = 0.5f;
    for (u32 i = 0; i < DirectionalShadowCascades::count; ++i) {
        const auto& matrix = cascades->matrices[i];
        for (const auto depth : {start, cascades->ends[i]}) {
            for (const auto x : {-2.0f, 2.0f}) {
                for (const auto y : {-1.0f, 1.0f}) {
                    const Vec3f corner{x * depth, y * depth, -depth};
                    const auto clip = project(matrix, corner);
                    EXPECT_LT(std::abs(clip.x), 1.0f);
                    EXPECT_LT(std::abs(clip.y), 1.0f);
                    EXPECT_LE(clip.z, 1.0f + tolerance);
                    const auto caster =
                        corner + directionTo * coverage.casterReach;
                    EXPECT_GE(project(matrix, caster).z, -tolerance);
                }
            }
        }
        EXPECT_LT(cascades->blendStarts[i], cascades->ends[i]);
        start = cascades->blendStarts[i];
    }
}

TEST(DirectionalShadowProjection, SnapsToWholeTexelsAndKeepsScaleWhenTurning) {
    auto camera = perspectiveCamera();
    const auto fit = [&] {
        return DirectionalShadowProjection::fitCascades(
            camera, directionTo, coverage, splits, resolution
        );
    };
    const auto first = fit();
    ASSERT_TRUE(first);
    const auto texel = 2.0f / (resolution * first->matrices.front()[0].x);
    const Vec3f point{0.1f, 0.0f, -1.0f};
    for (const auto shift : {0.4f, 5.3f}) {
        camera.worldToView =
            glm::translate(Mat4f{1.0f}, Vec3f{-shift * texel, 0, 0});
        const auto moved = fit();
        ASSERT_TRUE(moved);
        for (u32 i = 0; i < DirectionalShadowCascades::count; ++i) {
            const auto before = project(first->matrices[i], point);
            const auto after = project(moved->matrices[i], point);
            const auto delta = (before.x - after.x) * resolution * 0.5f;
            EXPECT_NEAR(delta, std::round(delta), tolerance);
            if (i == 0) {
                EXPECT_NEAR(delta, std::round(shift), tolerance);
            }
        }
    }

    camera.worldToView = glm::rotate(Mat4f{1.0f}, 0.7f, Vec3f{0, 1, 0});
    const auto turned = fit();
    ASSERT_TRUE(turned);
    for (u32 i = 0; i < DirectionalShadowCascades::count; ++i) {
        EXPECT_FLOAT_EQ(first->matrices[i][0].x, turned->matrices[i][0].x);
        EXPECT_FLOAT_EQ(first->matrices[i][1].y, turned->matrices[i][1].y);
    }
}

TEST(DirectionalShadowProjection, CapsOrthographicCascadesAtCameraFar) {
    const CameraMatrices camera{
        .viewToClip = glm::orthoRH_ZO(-3.0f, 1.0f, -1.0f, 2.0f, 0.0f, 2.0f)
    };
    const auto cascades = DirectionalShadowProjection::fitCascades(
        camera, directionTo, coverage, splits, resolution
    );
    ASSERT_TRUE(cascades);
    EXPECT_EQ(cascades->ends, Vec3f(0.5f, 1.0f, 2.0f));
    const auto corner =
        project(cascades->matrices.back(), {-3.0f, 2.0f, -2.0f});
    EXPECT_LT(std::abs(corner.x), 1.0f);
    EXPECT_LT(std::abs(corner.y), 1.0f);
    EXPECT_NEAR(corner.z, 1.0f, tolerance);
}

TEST(
    DirectionalShadowProjection, RejectsCollapsedCascadesAndInsufficientPadding
) {
    const auto expectInvalid = [](Vec2f fractions, u32 size) {
        const auto result = DirectionalShadowProjection::fitCascades(
            perspectiveCamera(), directionTo, coverage, fractions, size
        );
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
    };
    expectInvalid({0.0f, 0.5f}, resolution);
    expectInvalid({0.6f, 0.5f}, resolution);
    expectInvalid({0.5f, 1.0f}, resolution);
    expectInvalid({0.5f, std::nextafter(0.5f, 1.0f)}, resolution);
    expectInvalid({0.5f, std::numeric_limits<f32>::quiet_NaN()}, resolution);
    expectInvalid(splits, 5);
}

TEST(DirectionalShadowProjection, RejectsInvalidCoverageAndCameraMatrices) {
    auto camera = perspectiveCamera();
    constexpr f32 infinity = std::numeric_limits<f32>::infinity();
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(camera, Vec3f{0.0f}, coverage)
    );
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(
            camera, {0.0f, infinity, 0.0f}, coverage
        )
    );
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(
            camera, directionTo, {.shadowDistance = 0.25f}
        )
    );
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(
            camera, directionTo, {.shadowDistance = infinity}
        )
    );
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(
            camera, directionTo, {.shadowDistance = 4.0f, .casterReach = -1.0f}
        )
    );

    auto invalid = camera;
    invalid.worldToView = Mat4f{0.0f};
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(invalid, directionTo, coverage)
    );
    invalid = camera;
    invalid.viewToClip = Mat4f{0.0f};
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(invalid, directionTo, coverage)
    );
    invalid.viewToClip = camera.viewToClip;
    invalid.viewToClip[2].z = infinity;
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(invalid, directionTo, coverage)
    );
    invalid.viewToClip = camera.viewToClip;
    invalid.viewToClip[0].z = 0.1f;
    EXPECT_FALSE(
        DirectionalShadowProjection::fit(invalid, directionTo, coverage)
    );
}

}  // namespace
