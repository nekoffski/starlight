#include "viewport/GizmoLayout.hh"

#include <gtest/gtest.h>

namespace sl::editor {

TEST(GizmoLayout, MatchesLogicalTargetsAcrossDisplayScales) {
    ViewportCamera camera;
    for (auto size : {Vec2u{800, 600}, Vec2u{1200, 900}, Vec2u{1600, 1200}}) {
        const auto view = camera.projection({800, 600}, size);
        ASSERT_TRUE(view);
        const auto layout =
            GizmoLayout::make({}, *view, GizmoMode::move, GizmoSpace::world);
        const auto hit = layout.hitTest({478, 300});
        ASSERT_TRUE(hit);
        EXPECT_EQ(hit->axis, 0);
        EXPECT_FALSE(layout.hitTest({400, 300}));

        EXPECT_TRUE(
            GizmoLayout::make(
                {.position = {0, 0, 20}}, *view, GizmoMode::move,
                GizmoSpace::world
            )
                .triangles.empty()
        );
        ASSERT_TRUE(camera.zoom(.3f));
    }
}

TEST(GizmoLayout, UsesDrawOrderForOverlappingVisibleHandles) {
    GizmoLayout layout{};
    EXPECT_FALSE(layout.hitTest({20, 20}));

    const auto triangle = [&](int axis) {
        return GizmoTriangle{
            {0, 0}, {0, 60}, {60, 0}, Vec4f{1}, {HandleKind::axis, axis}
        };
    };
    layout.triangles = {triangle(0), triangle(1)};

    const auto hit = layout.hitTest({20, 20});
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->axis, 1);
    EXPECT_FALSE(layout.hitTest({50, 50}));
}
}  // namespace sl::editor
