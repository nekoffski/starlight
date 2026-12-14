#include "scene/SceneSession.hh"

#include <gtest/gtest.h>

namespace sl::editor {
namespace {

TEST(SceneSession, AttachesTheSampleAtDistinctPositionsAndPreservesTransforms) {
    SceneSession session;
    const auto model = Model::create({{.name = "Trail Marker"}});
    ASSERT_TRUE(model);
    ASSERT_TRUE(session.seedStarterScene(*model));
    EXPECT_EQ(session.entities().size(), 2);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::model));
    const auto first = session.selectedEntity();
    ASSERT_TRUE(first);
    const auto firstTransform = first->read<Transform>();
    ASSERT_TRUE(firstTransform);
    EXPECT_FLOAT_EQ(firstTransform->entityToWorld[3].x, 0.75f);
    EXPECT_EQ(first->get<ModelComponent>().model, *model);
    EXPECT_FALSE(session.addComponent(ComponentKind::model));

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto second = session.selectedEntity();
    ASSERT_TRUE(second);
    const auto secondTransform = second->read<Transform>();
    ASSERT_TRUE(secondTransform);
    EXPECT_FLOAT_EQ(secondTransform->entityToWorld[3].x, 2.25f);
    ASSERT_TRUE(session.addComponent(ComponentKind::model));
    EXPECT_EQ(
        secondTransform->entityToWorld, second->get<Transform>().entityToWorld
    );
}

TEST(SceneSession, RejectsUnavailableComponentsWithoutLeavingPartialEdits) {
    Config::Renderer limits;
    limits.maxPointLights = 1;
    SceneSession session{limits};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.addEntity());
    const auto selected = session.selectedEntity();
    ASSERT_TRUE(selected);
    EXPECT_FALSE(session.addComponent(ComponentKind::pointLight));
    EXPECT_FALSE(session.addComponent(ComponentKind::model));
    EXPECT_EQ(session.selectedEntity(), selected);
    EXPECT_FALSE(selected->read<Transform>());
    EXPECT_FALSE(selected->read<PointLightComponent>());
    EXPECT_FALSE(selected->read<ModelComponent>());

    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    EXPECT_TRUE(selected->read<DirectionalLightComponent>());
    EXPECT_FALSE(selected->read<Transform>());
}

TEST(SceneSession, RejectsForeignAndExpiredSelections) {
    SceneSession session;
    ASSERT_TRUE(session.addEntity());
    const auto selected = session.selectedEntity();
    Scene foreignScene;
    const auto foreign = foreignScene.createEntity();
    ASSERT_TRUE(foreign);
    EXPECT_FALSE(session.selectEntity(foreign->asReadOnly()));
    ASSERT_TRUE(foreign->destroy());
    EXPECT_FALSE(session.selectEntity(foreign->asReadOnly()));
    EXPECT_EQ(session.selectedEntity(), selected);
    ASSERT_TRUE(session.selectEntity({}));
    EXPECT_FALSE(session.addComponent(ComponentKind::transform));
}

}  // namespace
}  // namespace sl::editor
