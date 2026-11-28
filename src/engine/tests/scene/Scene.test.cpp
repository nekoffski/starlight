#include "starlight/scene/Scene.hh"

#include <gtest/gtest.h>

#include <limits>

#include "starlight/scene/RenderRequestBuilder.hh"

namespace {

using namespace sl;

TEST(Scene, RenderRequestRetainsTheSameImmutableDirectionalLight) {
    Scene scene;
    scene.addDirectionalLight({.intensity = 0.5f});

    const auto request = RenderRequestBuilder{}.addScene(scene).build();
    ASSERT_TRUE(request);
    ASSERT_EQ(request->scene.directionalLights.size(), 1);
    EXPECT_EQ(
        request->scene.directionalLights.front(),
        scene.directionalLights().front()
    );

    scene.addDirectionalLight({.intensity = 1.0f});
    const auto updated = RenderRequestBuilder{}.addScene(scene).build();
    ASSERT_TRUE(updated);
    ASSERT_EQ(updated->scene.directionalLights.size(), 2);
    EXPECT_EQ(
        updated->scene.directionalLights.front(),
        request->scene.directionalLights.front()
    );
    EXPECT_EQ(
        updated->scene.directionalLights.back(),
        scene.directionalLights().back()
    );
    EXPECT_EQ(request->scene.directionalLights.size(), 1);
    EXPECT_EQ(request->scene.directionalLights.front()->intensity, 0.5f);
}

TEST(Scene, RequestAssemblyRetainsLightsFromEachScene) {
    Scene first;
    first.addDirectionalLight({.intensity = 0.5f});
    Scene second;
    second.addDirectionalLight({.intensity = 0.75f});

    const auto request =
        RenderRequestBuilder{}.addScene(first).addScene(second).build();
    ASSERT_TRUE(request);
    EXPECT_EQ(
        request->scene.directionalLights, (std::vector{
                                              first.directionalLights().front(),
                                              second.directionalLights().front()
                                          })
    );
}

TEST(Scene, KeepsStableIdsAcrossRemovalAndNeverReusesThem) {
    const auto model = Model::create({{}});
    ASSERT_TRUE(model);
    Scene scene;
    const auto first = scene.addModel(*model);
    const auto second = scene.addModel(*model);
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    EXPECT_NE(*first, *second);
    ASSERT_TRUE(scene.remove(*first));
    const auto transform = glm::translate(Mat4f{1.0f}, Vec3f{1, 2, 3});
    ASSERT_TRUE(scene.setTransform(*second, transform));
    const auto third = scene.addModel(*model);
    ASSERT_TRUE(third);
    EXPECT_NE(*third, *first);
    EXPECT_FALSE(scene.remove(*first));
    EXPECT_FALSE(scene.setTransform(*first, Mat4f{1.0f}));
    const auto instances = scene.modelInstances();
    ASSERT_EQ(instances.size(), 2);
    EXPECT_EQ(instances[0].entity, *second);
    EXPECT_EQ(instances[0].modelToWorld, transform);
    EXPECT_EQ(instances[1].entity, *third);
}

TEST(Scene, SharesModelsAndReturnsIndependentInstanceSnapshots) {
    auto model = Model::create({{}});
    ASSERT_TRUE(model);
    const std::weak_ptr<const Model> weak = *model;
    Scene scene;
    const auto first = scene.addModel(*model);
    const auto second = scene.addModel(*model);
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    model->reset();
    {
        auto snapshot = scene.modelInstances();
        ASSERT_EQ(snapshot.size(), 2);
        EXPECT_EQ(snapshot[0].model, snapshot[1].model);
        snapshot[0].modelToWorld = Mat4f{2.0f};
        EXPECT_EQ(scene.modelInstances()[0].modelToWorld, Mat4f{1.0f});
        ASSERT_TRUE(scene.remove(*first));
        ASSERT_TRUE(scene.remove(*second));
        EXPECT_TRUE(scene.modelInstances().empty());
        EXPECT_FALSE(weak.expired());
    }
    EXPECT_TRUE(weak.expired());
}

TEST(Scene, RejectsInvalidInputsWithoutChangingStoredInstances) {
    const auto model = Model::create({{}});
    ASSERT_TRUE(model);
    Scene scene;
    EXPECT_FALSE(scene.addModel({}));
    for (const auto value :
         {std::numeric_limits<f32>::quiet_NaN(),
          std::numeric_limits<f32>::infinity()}) {
        Mat4f invalid{1.0f};
        invalid[0][0] = value;
        EXPECT_FALSE(scene.addModel(*model, invalid));
    }
    EXPECT_TRUE(scene.modelInstances().empty());
    const auto entity = scene.addModel(*model);
    ASSERT_TRUE(entity);
    Mat4f invalid{1.0f};
    invalid[3][0] = std::numeric_limits<f32>::infinity();
    EXPECT_FALSE(scene.setTransform(*entity, invalid));
    EXPECT_FALSE(scene.setTransform(EntityId{0}, Mat4f{1.0f}));
    EXPECT_FALSE(scene.remove(EntityId{0}));
    const auto instances = scene.modelInstances();
    ASSERT_EQ(instances.size(), 1);
    EXPECT_EQ(instances[0].modelToWorld, Mat4f{1.0f});
}

}  // namespace
