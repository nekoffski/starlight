#include "starlight/scene/Scene.hh"

#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>

#include "starlight/scene/RenderRequestBuilder.hh"

namespace {

using namespace sl;

static_assert(not std::is_copy_constructible_v<details::Registry>);
static_assert(not std::is_move_constructible_v<details::Registry>);

template <typename Handle>
concept CanAddName =
    requires(Handle entity) { entity.template add<Name>("Name"); };

static_assert(CanAddName<Entity>);
static_assert(not CanAddName<EntityView>);

struct ConstAssignable {
    ConstAssignable() = default;
    ConstAssignable(const ConstAssignable&) = default;

    const ConstAssignable& operator=(const ConstAssignable& other) const {
        value = other.value;
        return *this;
    }

    friend void swap(
        const ConstAssignable& first, const ConstAssignable& second
    ) {
        std::swap(first.value, second.value);
    }

    mutable int value{0};
};

template <typename T>
concept CanReadComponent =
    requires(EntityView entity) { entity.template read<T>(); };

static_assert(std::copyable<const ConstAssignable>);
static_assert(not CanReadComponent<const ConstAssignable>);

TEST(EcsRegistry, RejectsDuplicateInitialComponentsWithoutPublishing) {
    struct Component {
        std::shared_ptr<int> value;
    };

    const auto registry = details::Registry::create();
    const auto existing = registry->createEntity();
    ASSERT_TRUE(existing);

    auto value = std::make_shared<int>(7);
    const std::weak_ptr<int> weak = value;
    const auto failed =
        registry->createEntity(Component{std::move(value)}, Component{});
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(weak.expired());
    EXPECT_EQ(registry->entitiesWith<>(), (std::vector{*existing}));
}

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

TEST(Scene, PointLightRequestsCapturePositionsWhenScenesAreCollected) {
    Scene scene;
    const PointLight light{
        .position = {1, 2, 3},
        .color = {0.25f, 0.5f, 1},
        .intensity = 2.0f,
        .range = 5.0f,
    };
    const Vec3f movedPosition{3, 2, 1};
    const auto entity = scene.addPointLight(light);
    ASSERT_TRUE(entity);

    RenderRequestBuilder beforeMove;
    beforeMove.addScene(scene);
    ASSERT_TRUE(scene.setPointLightPosition(*entity, movedPosition));
    RenderRequestBuilder afterMove;
    afterMove.addScene(scene);
    ASSERT_TRUE(scene.remove(*entity));

    const auto original = beforeMove.build();
    ASSERT_TRUE(original);
    ASSERT_EQ(original->scene.pointLights.size(), 1);
    EXPECT_EQ(original->scene.pointLights.front().position, light.position);
    const auto moved = afterMove.build();
    ASSERT_TRUE(moved);
    ASSERT_EQ(moved->scene.pointLights.size(), 1);
    const auto& snapshot = moved->scene.pointLights.front();
    EXPECT_EQ(snapshot.position, movedPosition);
    EXPECT_EQ(snapshot.color, light.color);
    EXPECT_EQ(snapshot.intensity, light.intensity);
    EXPECT_EQ(snapshot.range, light.range);

    const auto removed = RenderRequestBuilder{}.addScene(scene).build();
    ASSERT_TRUE(removed);
    EXPECT_TRUE(removed->scene.pointLights.empty());
}

TEST(Scene, PointLightsShareEntityIdsAndRejectInvalidEdits) {
    Scene scene;
    const auto model = Model::create({{}});
    ASSERT_TRUE(model);
    EXPECT_FALSE(scene.addPointLight({.range = 0.0f}));
    EXPECT_TRUE(scene.pointLights().empty());

    const Vec3f position{1, 2, 3};
    const auto entity = scene.addPointLight({.position = position});
    ASSERT_TRUE(entity);
    const auto modelEntity = scene.addModel(*model);
    ASSERT_TRUE(modelEntity);
    EXPECT_EQ(scene.entitiesWith<>(), (std::vector{*modelEntity}));
    const auto infinity = std::numeric_limits<f32>::infinity();
    EXPECT_FALSE(scene.setPointLightPosition(*entity, {0, infinity, 0}));
    ASSERT_EQ(scene.pointLights().size(), 1);
    EXPECT_EQ(scene.pointLights().front().light.position, position);

    ASSERT_TRUE(scene.remove(*entity));
    const auto replacement = scene.addPointLight({});
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->get(), entity->get() + 2);
    EXPECT_FALSE(scene.setPointLightPosition(*entity, {0, 0, 0}));
    EXPECT_FALSE(scene.remove(*entity));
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
    ASSERT_TRUE(first->destroy());
    const auto transform = glm::translate(Mat4f{1.0f}, Vec3f{1, 2, 3});
    ASSERT_TRUE(scene.setTransform(*second, transform));
    const auto third = scene.addModel(*model);
    ASSERT_TRUE(third);
    EXPECT_NE(*third, *first);
    EXPECT_FALSE(first->destroy());
    EXPECT_FALSE(scene.setTransform(*first, Mat4f{1.0f}));
    EXPECT_EQ(
        (scene.entitiesWith<Transform, ModelComponent>()),
        (std::vector{*second, *third})
    );
    const auto stored = second->read<Transform>();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->entityToWorld, transform);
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
        const auto firstModel = first->read<ModelComponent>();
        const auto secondModel = second->read<ModelComponent>();
        ASSERT_TRUE(firstModel);
        ASSERT_TRUE(secondModel);
        EXPECT_EQ(firstModel->model, secondModel->model);
        auto transform = first->read<Transform>();
        ASSERT_TRUE(transform);
        transform->entityToWorld = Mat4f{2.0f};
        const auto stored = first->read<Transform>();
        ASSERT_TRUE(stored);
        EXPECT_EQ(stored->entityToWorld, Mat4f{1.0f});
        ASSERT_TRUE(first->destroy());
        ASSERT_TRUE(second->destroy());
        EXPECT_TRUE(scene.entitiesWith<ModelComponent>().empty());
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
    EXPECT_TRUE(scene.entitiesWith<>().empty());
    const auto entity = scene.addModel(*model);
    ASSERT_TRUE(entity);
    Mat4f invalid{1.0f};
    invalid[3][0] = std::numeric_limits<f32>::infinity();
    EXPECT_FALSE(scene.setTransform(*entity, invalid));
    EXPECT_FALSE(scene.setTransform(Entity{}, Mat4f{1.0f}));
    EXPECT_FALSE(Entity{}.destroy());
    EXPECT_EQ(scene.entitiesWith<>(), (std::vector{*entity}));
    const auto stored = entity->read<Transform>();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->entityToWorld, Mat4f{1.0f});
}

TEST(Scene, TypedComponentsHaveCheckedEditsAndOwnedQueryMembership) {
    Scene scene;
    const auto first = scene.createEntity();
    const auto second = scene.createEntity();
    ASSERT_TRUE(first && second);
    EXPECT_EQ(scene.entitiesWith<>(), (std::vector{*first, *second}));
    const auto absent = first->read<Name>();
    ASSERT_FALSE(absent);
    EXPECT_EQ(absent.error().code(), ErrorCode::componentNotFound);
    EXPECT_FALSE(first->set(Name{"Missing"}));

    ASSERT_TRUE(second->add<Name>("Second"));
    ASSERT_TRUE(first->add<Name>("First"));
    EXPECT_FALSE(first->add<Name>("Duplicate"));
    const auto originalName = first->read<Name>();
    ASSERT_TRUE(originalName);
    EXPECT_EQ(originalName->get(), "First");
    EXPECT_FALSE(first->add<ModelComponent>(ModelRef{}));
    ASSERT_TRUE(first->add<Transform>());
    EXPECT_EQ(scene.entitiesWith<Name>(), (std::vector{*first, *second}));
    const auto matches = std::as_const(scene).entitiesWith<Name, Transform>();
    ASSERT_EQ(matches, (std::vector{first->asReadOnly()}));

    const Name renamed{"Renamed"};
    ASSERT_TRUE(first->set(renamed));
    const auto updated = matches.front().read<Name>();
    ASSERT_TRUE(updated);
    EXPECT_EQ(updated->get(), "Renamed");
    const auto removed = first->remove<Name>();
    ASSERT_TRUE(removed && *removed);
    const auto removedName = matches.front().read<Name>();
    ASSERT_FALSE(removedName);
    EXPECT_EQ(removedName.error().code(), ErrorCode::componentNotFound);
    const auto missing = first->remove<Name>();
    ASSERT_TRUE(missing);
    EXPECT_FALSE(*missing);
    EXPECT_TRUE((scene.entitiesWith<Name, Transform>().empty()));
    EXPECT_EQ(matches.front(), *first);
}

TEST(Scene, HandlesRetainSceneIdentityWithoutKeepingScenesAlive) {
    Entity expired;
    EntityView expiredView;
    {
        Scene scene;
        const auto model = Model::create({{}});
        ASSERT_TRUE(model);
        const auto entity = scene.addModel(*model);
        ASSERT_TRUE(entity);
        expired = *entity;
        expiredView = entity->asReadOnly();

        Scene other;
        const auto foreign = other.addModel(*model);
        ASSERT_TRUE(foreign);
        EXPECT_NE(*foreign, expired);
        EXPECT_FALSE(other.setTransform(expired, Mat4f{2.0f}));
    }
    EXPECT_EQ(expired, expiredView);
    const auto expiredModel = expired.read<ModelComponent>();
    ASSERT_FALSE(expiredModel);
    EXPECT_EQ(expiredModel.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(expiredView.read<ModelComponent>());
    EXPECT_FALSE(expired.add<Name>("Expired"));
    EXPECT_FALSE(expired.remove<Name>());
    EXPECT_FALSE(expired.destroy());

    Scene replacement;
    const auto entity = replacement.createEntity();
    ASSERT_TRUE(entity);
    EXPECT_NE(expired, *entity);
}

TEST(Scene, SupportsGameDefinedComponentsInIndependentRegistries) {
    struct Health {
        int current;
    };
    struct Inventory {
        std::shared_ptr<int> item;
    };

    Scene scene;
    const auto first = scene.createEntity();
    const auto second = scene.createEntity();
    ASSERT_TRUE(first && second);
    const auto absent = first->read<Health>();
    ASSERT_FALSE(absent);
    EXPECT_EQ(absent.error().code(), ErrorCode::componentNotFound);
    const auto removedAbsent = first->remove<Health>();
    ASSERT_TRUE(removedAbsent);
    EXPECT_FALSE(*removedAbsent);
    EXPECT_FALSE(first->set(Health{10}));
    EXPECT_TRUE(scene.entitiesWith<Health>().empty());

    ASSERT_TRUE(second->add<Health>(20));
    ASSERT_TRUE(first->add<Health>(10));
    ASSERT_TRUE(first->add<Transform>());
    EXPECT_FALSE(first->add<Health>(99));
    EXPECT_EQ(scene.entitiesWith<Health>(), (std::vector{*first, *second}));
    EXPECT_EQ(
        (std::as_const(scene).entitiesWith<Transform, Health>()),
        (std::vector{first->asReadOnly()})
    );
    ASSERT_TRUE(first->set(Health{15}));
    const auto health = first->read<Health>();
    ASSERT_TRUE(health);
    EXPECT_EQ(health->current, 15);

    Scene other;
    const auto otherEntity = other.createEntity();
    ASSERT_TRUE(otherEntity);
    EXPECT_TRUE(other.entitiesWith<Health>().empty());
    ASSERT_TRUE(otherEntity->add<Health>(30));
    EXPECT_EQ(other.entitiesWith<Health>(), (std::vector{*otherEntity}));

    auto item = std::make_shared<int>(7);
    std::weak_ptr<int> weak = item;
    ASSERT_TRUE(first->add<Inventory>(std::move(item)));
    ASSERT_TRUE(first->destroy());
    EXPECT_TRUE(weak.expired());
    EXPECT_EQ(scene.entitiesWith<Health>(), (std::vector{*second}));
}

TEST(Scene, FailedCustomComponentReplacementKeepsTheOriginalValue) {
    struct Health {
        explicit Health(int value) : current(value) {}
        Health(const Health& other) : current(other.current) {
            if (current < 0) {
                throw std::runtime_error("Failed to copy health");
            }
        }
        Health(Health&&) = default;
        Health& operator=(const Health& other) {
            current = other.current;
            if (current < 0) {
                throw std::runtime_error("Failed to assign health");
            }
            return *this;
        }
        Health& operator=(Health&&) = default;

        int current;
    };

    Scene scene;
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Health>(10));
    EXPECT_THROW(entity->set(Health{-1}), std::runtime_error);
    const auto original = entity->read<Health>();
    ASSERT_TRUE(original);
    EXPECT_EQ(original->current, 10);

    ASSERT_TRUE(entity->set(Health{20}));
    const auto updated = entity->read<Health>();
    ASSERT_TRUE(updated);
    EXPECT_EQ(updated->current, 20);
}

}  // namespace
