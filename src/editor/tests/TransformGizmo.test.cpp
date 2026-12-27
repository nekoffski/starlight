#include "viewport/TransformGizmo.hh"

#include <gtest/gtest.h>

namespace sl::editor {

TEST(TransformGizmo, CapturesWithoutHoverAndRollsBackInterruptedEdits) {
    SceneSession session{.25f};
    TransformGizmo gizmo{session};
    const auto view = ViewportCamera{}.projection({800, 600}, {800, 600});
    ASSERT_TRUE(view);
    const Vec2f press{478, 300}, move{525, 300};

    ASSERT_TRUE(session.addEntity());
    EXPECT_FALSE(gizmo.press(*view, press));
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto selected = session.selectedEntity();
    ASSERT_TRUE(selected);
    const auto target = *selected;

    const auto revision = session.revision();
    ASSERT_TRUE(gizmo.press(*view, press));
    gizmo.setMode(GizmoMode::rotate);
    EXPECT_EQ(gizmo.mode(), GizmoMode::move);

    gizmo.move(*view, press + Vec2f{2, 0}, 10);
    EXPECT_EQ(session.transformValues(target), TransformValues{});

    gizmo.move(*view, move, 10);
    const auto duringDrag = session.transformValues(target);
    ASSERT_TRUE(duringDrag);
    EXPECT_GT(duringDrag->position.x, 0);
    EXPECT_EQ(session.revision(), revision);

    auto resized = *view;
    resized.pixels *= 2;
    gizmo.checkProjection(resized);
    EXPECT_FALSE(gizmo.captured());
    EXPECT_EQ(session.transformValues(target), TransformValues{});

    ASSERT_TRUE(session.selectEntity({}));
    gizmo.release(*view, move, 10);
    EXPECT_EQ(session.revision(), revision);
    EXPECT_TRUE(gizmo.layout(*view).triangles.empty());

    ASSERT_TRUE(session.selectEntity(target));
    ASSERT_TRUE(gizmo.press(*view, press));
    gizmo.release(*view, move, 10);
    const auto committed = session.transformValues(target);
    ASSERT_TRUE(committed);
    EXPECT_GT(committed->position.x, 0);
    EXPECT_EQ(session.revision(), revision + 1);
}

}  // namespace sl::editor
