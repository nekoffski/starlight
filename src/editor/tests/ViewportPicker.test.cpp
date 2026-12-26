#include "viewport/ViewportPicker.hh"

#include <gtest/gtest.h>

#include "scene/SceneSession.hh"

namespace sl::editor {

TEST(ViewportPicker, SelectsFirstCustomBoxOnTiesAndClearsOnlyOnSuccessfulMiss) {
    SceneSession session{0.1f};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::boundingBox));
    const auto first = session.selectedEntity();
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::boundingBox));
    const auto second = session.selectedEntity();
    ASSERT_TRUE(second);
    const Segment3f ray{{0, 0, 4}, {0, 0, -4}};
    const auto revision = session.revision();
    ASSERT_TRUE(ViewportPicker::selectAt(session, ray));
    EXPECT_EQ(session.selectedEntity(), first);
    EXPECT_EQ(session.revision(), revision);
    ASSERT_TRUE(session.selectEntity(second));
    ASSERT_TRUE(session.setTransform(*second, {.position = {0, 0, 2}}));
    ASSERT_TRUE(ViewportPicker::selectAt(session, ray));
    EXPECT_EQ(session.selectedEntity(), second);
    EXPECT_FALSE(ViewportPicker::selectAt(session, {{0, 0, 0}, {0, 0, 0}}));
    EXPECT_EQ(session.selectedEntity(), second);
    ASSERT_TRUE(ViewportPicker::selectAt(session, {{0, 0, 4}, {0, 0, 3}}));
    EXPECT_FALSE(session.selectedEntity());
}

}  // namespace sl::editor
