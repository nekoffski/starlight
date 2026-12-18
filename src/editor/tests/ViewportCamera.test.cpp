#include "viewport/ViewportCamera.hh"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace sl::editor {
namespace {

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
