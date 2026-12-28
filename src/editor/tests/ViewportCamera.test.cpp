#include "viewport/ViewportCamera.hh"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace sl::editor {
namespace {

TEST(ViewportCamera, ProjectsPickedEndpointsBackToTheDrawablePixel) {
    ViewportCamera camera;
    ASSERT_TRUE(camera.pan({50, 20}, 500));
    ASSERT_TRUE(camera.orbit({31, -12}));
    ASSERT_TRUE(camera.zoom(2));

    const auto view = camera.projection({800, 600}, {800, 600});
    ASSERT_TRUE(view);
    const auto outside = view->pickSegment({800, 0});
    ASSERT_FALSE(outside);
    EXPECT_EQ(outside.error().code(), kc::ErrorCode::invalidArgument);

    const auto empty = camera.projection({800, 600}, {0, 600});
    ASSERT_FALSE(empty);
    EXPECT_EQ(empty.error().code(), kc::ErrorCode::invalidArgument);

    for (const Vec2u size :
         {Vec2u{801, 600}, Vec2u{1602, 1200}, Vec2u{720, 1280}}) {
        const Vec2f position{0.25f, 0.75f};
        const auto logicalSize = Vec2f{size} / 1.5f;
        const auto projection = camera.projection(logicalSize, size);
        ASSERT_TRUE(projection);
        const auto ray = projection->pickSegment(position * Vec2f{size} / 1.5f);
        ASSERT_TRUE(ray);
        const auto matrices = camera.camera().matrices(f32(size.x) / size.y);
        ASSERT_TRUE(matrices);
        const auto pixel = glm::floor(position * Vec2f{size}) + 0.5f;
        for (const auto& point : {ray->start, ray->end}) {
            const auto clip = matrices->worldToClip() * Vec4f{point, 1};
            EXPECT_NEAR((1 + clip.x / clip.w) * size.x / 2, pixel.x, 0.05f);
            EXPECT_NEAR((1 - clip.y / clip.w) * size.y / 2, pixel.y, 0.05f);
            EXPECT_NEAR(clip.z / clip.w, point == ray->start ? 0 : 1, 0.001f);
        }
    }
}

TEST(ViewportCamera, InitiallyFramesAUnitCubeAtTheOrigin) {
    ViewportCamera viewport;
    const auto matrices = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(matrices);
    const auto worldToClip = matrices->viewToClip * matrices->worldToView;
    for (f32 x : {-0.5f, 0.5f}) {
        for (f32 y : {-0.5f, 0.5f}) {
            for (f32 z : {-0.5f, 0.5f}) {
                const auto clip = worldToClip * Vec4f{x, y, z, 1.0f};
                ASSERT_GT(clip.w, 0.0f);
                EXPECT_LT(std::abs(clip.x / clip.w), 1.0f);
                EXPECT_LT(std::abs(clip.y / clip.w), 1.0f);
            }
        }
    }
}

TEST(ViewportCamera, CentersTheOrbitOnAPointAtTheCurrentAngleAndDistance) {
    ViewportCamera viewport;
    ASSERT_TRUE(viewport.orbit({24, 18}));
    ASSERT_TRUE(viewport.zoom(2));
    const auto initial = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(initial);

    ASSERT_TRUE(viewport.pan({32, -14}, 420));
    const Vec3f target{5, -2, 3};
    ASSERT_TRUE(viewport.centerOn(target));
    const auto centered = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(centered);
    EXPECT_EQ(Mat3f{centered->worldToView}, Mat3f{initial->worldToView});
    const auto point = centered->worldToView * Vec4f{target, 1};
    EXPECT_NEAR(point.x, 0, 0.0001f);
    EXPECT_NEAR(point.y, 0, 0.0001f);
    EXPECT_NEAR(point.z, initial->worldToView[3].z, 0.0001f);

    ASSERT_TRUE(viewport.orbit({60, -35}));
    const auto view = viewport.projection({800, 600}, {800, 600});
    ASSERT_TRUE(view);
    const auto pixel = view->project(target);
    ASSERT_TRUE(pixel);
    EXPECT_NEAR(pixel->x, 400, 0.001f);
    EXPECT_NEAR(pixel->y, 300, 0.001f);
}

TEST(ViewportCamera, OrbitPanAndZoomMoveTheViewAndPreserveProjection) {
    ViewportCamera viewport;
    const auto initial = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(initial);

    ASSERT_TRUE(viewport.orbit({24.0f, 18.0f}));
    const auto orbited = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(orbited);
    EXPECT_NE(initial->worldToView, orbited->worldToView);

    ASSERT_TRUE(viewport.pan({32.0f, -14.0f}, 420.0f));
    const auto panned = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(panned);
    EXPECT_NE(orbited->worldToView, panned->worldToView);
    EXPECT_EQ(Vec3f{orbited->worldToView[0]}, Vec3f{panned->worldToView[0]});

    ASSERT_TRUE(viewport.zoom(2.0f));
    const auto zoomed = viewport.camera().matrices(1.25f);
    ASSERT_TRUE(zoomed);
    EXPECT_NE(panned->worldToView, zoomed->worldToView);
    EXPECT_EQ(initial->viewToClip, zoomed->viewToClip);
}

TEST(ViewportCamera, ClampsLargeGesturesAndRejectsAnInvalidPanWithoutMoving) {
    ViewportCamera viewport;
    ASSERT_TRUE(viewport.orbit({1.0e6f, -1.0e6f}));
    ASSERT_TRUE(viewport.zoom(1.0e6f));
    const auto near = viewport.camera().matrices(1.0f);
    ASSERT_TRUE(near);
    EXPECT_TRUE(isFinite(near->worldToView));

    ASSERT_TRUE(viewport.zoom(-1.0e6f));
    const auto far = viewport.camera().matrices(1.0f);
    ASSERT_TRUE(far);
    EXPECT_TRUE(isFinite(far->worldToView));
    EXPECT_NE(near->worldToView, far->worldToView);

    EXPECT_FALSE(viewport.pan({1.0f, 1.0f}, 0.0f));
    EXPECT_FALSE(viewport.orbit({std::numeric_limits<f32>::quiet_NaN(), 0.0f}));
    const auto after = viewport.camera().matrices(1.0f);
    ASSERT_TRUE(after);
    EXPECT_EQ(far->worldToView, after->worldToView);
}

}  // namespace
}  // namespace sl::editor
