#include "starlight/scene/Scene.hh"

#include <gtest/gtest.h>

#include <concepts>
#include <kcore/Random.hh>
#include <kcore/io/FileSystem.hh>
#include <limits>
#include <memory>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

#include "starlight/scene/EntityBounds.hh"
#include "starlight/scene/RenderRequestBuilder.hh"
#include "starlight/scene/SceneSerializer.hh"

namespace {

using namespace sl;

static_assert(not std::is_copy_constructible_v<details::Registry>);
static_assert(not std::is_move_constructible_v<details::Registry>);

template <typename Handle>
concept CanAddName =
    requires(Handle entity) { entity.template add<Name>("Name"); };

static_assert(CanAddName<Entity>);
static_assert(not CanAddName<EntityView>);
static_assert(std::same_as<decltype(Entity{}.get<Name>()), const Name&>);
static_assert(
    std::same_as<decltype(EntityView{}.find<Name>()), Result<const Name*>>
);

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

template <typename T>
testing::AssertionResult hasInvalidArgument(const Result<T>& result) {
    if (result) {
        return testing::AssertionFailure()
               << "Expected invalidArgument, got success";
    }
    if (result.error().code() == kc::ErrorCode::invalidArgument) {
        return testing::AssertionSuccess();
    }
    return testing::AssertionFailure()
           << "Expected invalidArgument, got " << result.error().code() << ": "
           << result.error().message();
}

TEST(Scene, RetainsAuthoredTransformAcrossPositionEdits) {
    const TransformValues authored{
        .position = {2, 3, 4},
        .rotationDegrees = {450, -40, 20},
        .scale = {2, -3, 4}
    };
    const auto transform = Transform::fromValues(authored);
    ASSERT_TRUE(transform);
    EXPECT_EQ(transform->authoredValues(), authored);
    const auto moved = transform->withPosition({3, 4, 5});
    ASSERT_TRUE(moved);
    auto expected = authored;
    expected.position = {3, 4, 5};
    EXPECT_EQ(moved->authoredValues(), expected);
    EXPECT_EQ(moved->entityToWorld()[0], transform->entityToWorld()[0]);
    EXPECT_EQ(moved->entityToWorld()[3], Vec4f(3, 4, 5, 1));
}

TEST(Scene, KeepsContinuousRotationAndSignedScale) {
    for (const auto pitch : {0.f, 90.f, -90.f, 100.f}) {
        const TransformValues start{
            .position = {1, 2, 3},
            .rotationDegrees = {18, pitch, 359},
            .scale = {1, -2, 3}
        };
        auto next = start;
        next.rotationDegrees.z = 361;
        const auto matrix =
            TransformValues{.rotationDegrees = next.rotationDegrees}.matrix();
        ASSERT_TRUE(matrix);
        const auto rotated = start.withRotation(Mat3f(*matrix));
        ASSERT_TRUE(rotated);
        EXPECT_EQ(rotated->position, start.position);
        EXPECT_EQ(rotated->scale, start.scale);
        EXPECT_LT(
            glm::length(rotated->rotationDegrees - next.rotationDegrees), .001f
        );
    }
}

TEST(Scene, DerivesEditableLegacyTransformsAndRejectsShear) {
    for (const auto pitch : {35.0f, 90.0f, -90.0f}) {
        const TransformValues authored{
            .position = {1, 2, 3},
            .rotationDegrees = {30, pitch, 72},
            .scale = {2, -3, 4}
        };
        const auto matrix = authored.matrix();
        ASSERT_TRUE(matrix);
        const auto derived = TransformValues::fromMatrix(*matrix);
        ASSERT_TRUE(derived);
        const auto recomposed = derived->matrix();
        ASSERT_TRUE(recomposed);
        for (int i = 0; i < 4; ++i) {
            EXPECT_NEAR(glm::distance((*recomposed)[i], (*matrix)[i]), 0, 1e-5);
        }
    }

    auto sheared = Mat4f{1};
    sheared[1].x = 0.25f;
    const auto rejectedShear = TransformValues::fromMatrix(sheared);
    ASSERT_FALSE(rejectedShear);
    EXPECT_EQ(rejectedShear.error().code(), kc::ErrorCode::invalidArgument);
    Scene scene;
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Transform>(sheared));
    EXPECT_EQ(entity->get<Transform>().entityToWorld(), sheared);
    EXPECT_FALSE(entity->get<Transform>().authoredValues());
}

TEST(Scene, ComposesFiniteTrsIndependentlyOfRendererNormalRange) {
    TransformValues values{.scale = {1e-39f, 1, 1}};
    const auto transform = Transform::fromValues(values);
    ASSERT_TRUE(transform);
    EXPECT_EQ(transform->authoredValues(), values);
    values.scale.x = 0;
    const auto zeroScale = Transform::fromValues(values);
    ASSERT_FALSE(zeroScale);
    EXPECT_EQ(zeroScale.error().code(), kc::ErrorCode::invalidArgument);
    values.scale.x = std::numeric_limits<f32>::infinity();
    const auto infiniteScale = Transform::fromValues(values);
    ASSERT_FALSE(infiniteScale);
    EXPECT_EQ(infiniteScale.error().code(), kc::ErrorCode::invalidArgument);
}

TEST(Scene, RetainsCanonicalAuthoredAnglesAtThePole) {
    const DirectionalLight light{.directionTo = {0, 3, 0}, .intensity = 4};
    const auto values =
        DirectionalLightValues::fromLightAndAngles(light, 73, 90);
    ASSERT_TRUE(values);
    const DirectionalLightComponent component{*values};
    EXPECT_EQ(component.values().azimuthDegrees(), 73);
    EXPECT_EQ(component.light()->directionTo, light.directionTo);
    const auto inconsistentAngles =
        DirectionalLightValues::fromLightAndAngles(light, 73, 45);
    ASSERT_FALSE(inconsistentAngles);
    EXPECT_EQ(
        inconsistentAngles.error().code(), kc::ErrorCode::invalidArgument
    );
    const auto invalidAzimuth =
        DirectionalLightValues::fromLightAndAngles(light, 360, 90);
    ASSERT_FALSE(invalidAzimuth);
    EXPECT_EQ(invalidAzimuth.error().code(), kc::ErrorCode::invalidArgument);
}

class SceneFiles : public testing::Test {
   protected:
    const kc::FileSystem fs;
    const kc::Path root =
        kc::Path::join(kc::Path::cwd(), kc::RandomEngine::get().uuid());
    const kc::Path path = kc::Path::join(root, "scene.scene");

    void SetUp() override { ASSERT_TRUE(fs.createDirectoryNew(root)); }
    void TearDown() override { EXPECT_TRUE(fs.removeAll(root)); }
};

TEST_F(SceneFiles, SavesExactAuthoredValuesWithoutAssets) {
    const TransformValues authored{
        .position = {2.23456789f, 3, 4},
        .rotationDegrees = {450.123456f, -40, 20},
        .scale = {2, -3.123456f, 4}
    };
    const auto transform = Transform::fromValues(authored);
    ASSERT_TRUE(transform);
    const SpotCone cone{
        .directionFrom = {0, -2, 1},
        .innerAngleDegrees = 18,
        .outerAngleDegrees = 30,
    };
    auto angles = DirectionalLightValues::fromLight(
        {.directionTo = {0, 3, 0}, .color = {1, 0.6f, 0.2f}}
    );
    ASSERT_TRUE(angles.setAnglesDegrees(73.123456f, 90));
    {
        Scene scene;
        const auto entity = scene.createEntity();
        ASSERT_TRUE(entity);
        ASSERT_TRUE(entity->add<Transform>(*transform));
        ASSERT_TRUE(entity->add<DirectionalLightComponent>(angles));
        ASSERT_TRUE(
            entity->add<PointLightComponent>(PointLightComponent{.cone = cone})
        );
        ASSERT_TRUE(entity->add<BoundingBoxComponent>(
            CustomBounds{{1, 2, 3}, {4, 5, 6}}
        ));
        ASSERT_TRUE(
            SceneSerializer::save(scene, path, SceneWriteMode::createNew)
        );
    }

    auto loaded = SceneSerializer{}.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();
    const auto entities = (*loaded)->entitiesWith<>();
    ASSERT_EQ(entities.size(), 1u);
    EXPECT_EQ(entities.front().get<Transform>(), *transform);
    EXPECT_EQ(entities.front().get<PointLightComponent>().cone, cone);
    EXPECT_EQ(
        entities.front().get<BoundingBoxComponent>(),
        (BoundingBoxComponent{CustomBounds{{1, 2, 3}, {4, 5, 6}}})
    );
    EXPECT_EQ(
        entities.front().get<DirectionalLightComponent>().values(), angles
    );

    const auto bytes = fs.readFile(path);
    ASSERT_TRUE(bytes);
    const auto occupied =
        SceneSerializer::save(Scene{}, path, SceneWriteMode::createNew);
    ASSERT_FALSE(occupied);
    EXPECT_EQ(occupied.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_EQ(fs.readFile(path), *bytes);
}

TEST_F(SceneFiles, LoadsLegacyDataAndRejectsMalformedAuthoredFields) {
    ASSERT_TRUE(fs.writeFile(
        path,
        R"({"version":1,"entities":[{"components":{"transform":{"entityToWorld":[[1,0,0,0],[0.2,1,0,0],[0,0,1,0],[1,2,3,1]]},"directionalLight":{"directionTo":[0,3,0],"intensity":2},"pointLight":{"color":[1,1,1],"intensity":1,"range":3,"castsShadows":false}}}]})"
    ));
    const SceneSerializer serializer;
    auto loaded = serializer.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();
    const auto entities = (*loaded)->entitiesWith<>();
    ASSERT_EQ(entities.size(), 1u);
    const auto entity = entities.front();
    EXPECT_FALSE(entity.get<Transform>().authoredValues());
    EXPECT_EQ(entity.get<DirectionalLightComponent>().light()->color, Vec3f(1));
    EXPECT_FALSE(entity.get<PointLightComponent>().cone);
    EXPECT_EQ(
        entity.get<DirectionalLightComponent>().values().directionTo(),
        Vec3f(0, 3, 0)
    );
    ASSERT_TRUE(SceneSerializer::save(**loaded, path));
    auto legacy = serializer.load(path);
    ASSERT_TRUE(legacy);
    const auto restored = (*legacy)->entitiesWith<>();
    ASSERT_EQ(restored.size(), 1u);
    EXPECT_EQ(restored.front().get<Transform>(), entity.get<Transform>());

    const Str invalid[] = {
        R"({"version":2,"entities":[{"components":{"rectLight":{"halfWidth":[1,0,0],"halfHeight":[1,1,0],"radiance":[1,1,1],"range":4}}}]})",
        R"({"version":2,"entities":[{"components":{"rectLight":{"halfWidth":[1,0,0],"halfHeight":[0,1,0],"radiance":[1,1,1],"range":4,"extra":0}}}]})",
        R"({"version":1,"entities":[{"components":{"directionalLight":{"directionTo":[0,1,0],"intensity":1,"color":[1,-1,0]}}}]})",
        R"({"version":2,"entities":[{"components":{"pointLight":{"color":[1,1,1],"intensity":1,"range":3,"castsShadows":false,"cone":{"directionFrom":[0,-1,0],"innerAngleDegrees":45,"outerAngleDegrees":15}}}}]})",
        R"({"version":2,"entities":[{"components":{"pointLight":{"color":[1,1,1],"intensity":1,"range":3,"castsShadows":false,"cone":{"directionFrom":[0,-1,0],"innerAngleDegrees":10,"outerAngleDegrees":15,"extra":0}}}}]})",
        R"({"version":2,"entities":[{"components":{"transform":{"position":[1,2,3],"scale":[1,1,1]}}}]})",
        R"({"version":2,"entities":[{"components":{"directionalLight":{"directionTo":[0,1,0],"intensity":1,"azimuthDegrees":73,"elevationDegrees":10}}}]})",
        R"({"version":3,"entities":[]})",
        R"({"version":2,"entities":[],"resources":{"bad":{"kind":"gltf","path":"missing.glb","shader":"shader.bin"}}})"
    };
    for (const auto& text : invalid) {
        ASSERT_TRUE(fs.writeFile(path, text));
        const auto rejected = serializer.load(path);
        ASSERT_FALSE(rejected) << text;
        EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument)
            << text;
    }
}

TEST_F(SceneFiles, RejectsAccessOutsideTheSerializerOrSceneThread) {
    const SceneSerializer serializer;
    const Scene scene;
    ASSERT_TRUE(SceneSerializer::save(scene, path));
    std::jthread worker([&] {
        const auto loaded = serializer.load(path);
        ASSERT_FALSE(loaded);
        EXPECT_EQ(loaded.error().code(), kc::ErrorCode::invalidArgument);
        const auto saved = SceneSerializer::save(scene, path);
        ASSERT_FALSE(saved);
        EXPECT_EQ(saved.error().code(), kc::ErrorCode::invalidArgument);
    });
    worker.join();
    EXPECT_TRUE(serializer.load(path));
}

TEST(Scene, ComponentTypesFollowCommittedMembership) {
    struct Custom {};
    Scene scene;
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    const auto view = entity->asReadOnly();
    EXPECT_EQ(view.componentTypes(), std::vector<std::type_index>{});
    ASSERT_TRUE(entity->add<Custom>());
    EXPECT_EQ(
        view.componentTypes(), std::vector<std::type_index>{typeid(Custom)}
    );
    ASSERT_TRUE(entity->remove<Custom>());
    EXPECT_EQ(view.componentTypes(), std::vector<std::type_index>{});
    ASSERT_TRUE(entity->destroy());
    EXPECT_TRUE(hasInvalidArgument(view.componentTypes()));
}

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

TEST(Scene, ModelAdditionCompletesBoundingBoxesAtCommit) {
    Scene scene;
    const auto model = Model::create({{}});
    ASSERT_TRUE(model);
    const auto created = scene.addModel(*model);
    ASSERT_TRUE(created);
    EXPECT_TRUE(created->read<BoundingBoxComponent>());
    const auto emptyBox = EntityBounds::worldBox(created->asReadOnly());
    ASSERT_TRUE(emptyBox);
    EXPECT_TRUE(emptyBox->empty());

    const auto direct = scene.createEntity();
    ASSERT_TRUE(direct);
    ASSERT_TRUE(direct->add<ModelComponent>(*model));
    EXPECT_TRUE(direct->read<BoundingBoxComponent>());

    const auto staged = scene.createEntity();
    ASSERT_TRUE(staged);
    const BoundingBoxComponent custom{CustomBounds{{1, 2, 3}, {4, 5, 6}}};
    ASSERT_TRUE(staged->transaction([&](EntityWriter& writer) {
        writer.add<ModelComponent>(*model);
        writer.add<BoundingBoxComponent>(custom);
        EXPECT_FALSE(staged->read<BoundingBoxComponent>());
    }));
    EXPECT_EQ(staged->get<BoundingBoxComponent>(), custom);
    ASSERT_TRUE(staged->set(ModelComponent{*model}));
    EXPECT_EQ(staged->get<BoundingBoxComponent>(), custom);

    const auto failed = scene.createEntity();
    ASSERT_TRUE(failed);
    EXPECT_FALSE(failed->transaction([&](EntityWriter& writer) {
        writer.add<ModelComponent>(*model);
        writer.add<BoundingBoxComponent>(CustomBounds{{0, 0, 0}, {-1, 1, 1}});
    }));
    EXPECT_FALSE(failed->read<ModelComponent>());
    EXPECT_FALSE(failed->read<BoundingBoxComponent>());
}

TEST(Scene, CapturesCustomWorldBoxesAsIndependentDrawValues) {
    Scene scene;
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(
        entity->add<BoundingBoxComponent>(CustomBounds{{1, 0, 0}, {1, 2, 3}})
    );
    ASSERT_TRUE(entity->add<Transform>(glm::scale(Mat4f{1}, Vec3f{2, 3, 4})));
    RenderRequestBuilder builder;
    ASSERT_TRUE(builder.setBoundingBoxes(scene, BoundingBoxDrawOptions{}));
    ASSERT_TRUE(entity->set(Transform{}));
    const auto request = builder.build();
    ASSERT_TRUE(request);
    ASSERT_EQ(request->boundingBoxes.boxes.size(), 1);
    EXPECT_EQ(request->boundingBoxes.boxes.front().center, (Vec3f{2, 0, 0}));
    EXPECT_EQ(
        request->boundingBoxes.boxes.front().halfExtents, (Vec3f{2, 6, 12})
    );
}

TEST(Scene, RenderRequestRetainsTheSameImmutableDirectionalLight) {
    Scene scene;
    const auto first = scene.addDirectionalLight({.intensity = 0.5f});
    ASSERT_TRUE(first);
    const auto firstLight = first->read<DirectionalLightComponent>();
    ASSERT_TRUE(firstLight);

    const auto request = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(request);
    ASSERT_EQ(request->scene.directionalLights.size(), 1);
    EXPECT_EQ(request->scene.directionalLights.front(), firstLight->light());

    const auto second = scene.addDirectionalLight({.intensity = 1.0f});
    ASSERT_TRUE(second);
    const auto secondLight = second->read<DirectionalLightComponent>();
    ASSERT_TRUE(secondLight);
    const auto updated = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(updated);
    ASSERT_EQ(updated->scene.directionalLights.size(), 2);
    EXPECT_EQ(
        updated->scene.directionalLights.front(),
        request->scene.directionalLights.front()
    );
    EXPECT_EQ(updated->scene.directionalLights.back(), secondLight->light());
    EXPECT_EQ(request->scene.directionalLights.size(), 1);
    EXPECT_EQ(request->scene.directionalLights.front()->intensity, 0.5f);
}

TEST(Scene, SettingAnotherSceneReplacesLightsAndPreservesViews) {
    Scene first;
    ASSERT_TRUE(first.addDirectionalLight({.intensity = 0.5f}));
    Scene second;
    ASSERT_TRUE(second.addDirectionalLight({.intensity = 0.75f}));

    RenderRequestBuilder builder;
    const Vec4f clearColor{0.25f};
    builder.addView({.target = {1}}).setClearColor(clearColor);
    const auto firstRequest = builder.setScene(first).build();
    const auto secondRequest = builder.setScene(second).build();
    ASSERT_TRUE(firstRequest);
    ASSERT_TRUE(secondRequest);
    ASSERT_EQ(firstRequest->scene.directionalLights.size(), 1);
    ASSERT_EQ(secondRequest->scene.directionalLights.size(), 1);
    EXPECT_EQ(firstRequest->scene.directionalLights.front()->intensity, 0.5f);
    EXPECT_EQ(secondRequest->scene.directionalLights.front()->intensity, 0.75f);
    ASSERT_EQ(secondRequest->views.size(), 1);
    EXPECT_EQ(secondRequest->views.front().target, SurfaceHandle{1});
    EXPECT_EQ(secondRequest->clearColor, clearColor);
}

TEST(Scene, DirectionalLightEditsKeepEarlierSnapshotsImmutable) {
    Scene scene;
    EXPECT_TRUE(hasInvalidArgument(
        scene.addDirectionalLight({.directionTo = Vec3f{0.0f}})
    ));
    EXPECT_TRUE(scene.entitiesWith<>().empty());

    DirectionalLight settings{.intensity = 0.5f, .color = {1, 0.5f, 0.2f}};
    const auto entity = scene.addDirectionalLight(settings);
    ASSERT_TRUE(entity);
    RenderRequestBuilder beforeEdit;
    beforeEdit.setScene(scene);

    EXPECT_TRUE(hasInvalidArgument(entity->set(
        DirectionalLightComponent{DirectionalLight{.intensity = -1.0f}}
    )));
    const auto original = entity->read<DirectionalLightComponent>();
    ASSERT_TRUE(original);
    EXPECT_EQ(original->light()->intensity, 0.5f);

    auto values = original->values();
    ASSERT_TRUE(values.setAnglesDegrees(25, 30));
    values.intensity = 2.0f;
    ASSERT_TRUE(entity->set(DirectionalLightComponent{values}));
    RenderRequestBuilder afterEdit;
    afterEdit.setScene(scene);
    settings.intensity = 3.0f;
    ASSERT_TRUE(entity->destroy());

    const auto before = beforeEdit.build();
    const auto after = afterEdit.build();
    ASSERT_TRUE(before && after);
    ASSERT_EQ(before->scene.directionalLights.size(), 1);
    ASSERT_EQ(after->scene.directionalLights.size(), 1);
    EXPECT_EQ(before->scene.directionalLights.front(), original->light());
    EXPECT_EQ(before->scene.directionalLights.front()->intensity, 0.5f);
    EXPECT_EQ(after->scene.directionalLights.front()->intensity, 2.0f);
    EXPECT_EQ(after->scene.directionalLights.front()->color, settings.color);
    EXPECT_TRUE(scene.entitiesWith<DirectionalLightComponent>().empty());
}

TEST_F(SceneFiles, RectLightsRetainAuthoredEdgesAndCaptureIndependentValues) {
    const RectLight light{
        .center = {1, 2, 3},
        .halfWidth = {0.6f, 0, 0.8f},
        .halfHeight = {0, 0.5f, 0},
        .radiance = {4, 2, 1},
        .range = 5,
    };
    Scene scene;
    ASSERT_TRUE(scene.addRectLight(light));
    ASSERT_TRUE(SceneSerializer::save(scene, path, SceneWriteMode::createNew));
    auto loaded = SceneSerializer{}.load(path);
    ASSERT_TRUE(loaded) << loaded.error().message();
    const auto entities =
        (*loaded)->entitiesWith<RectLightComponent, Transform>();
    ASSERT_EQ(entities.size(), 1u);
    const auto& entity = entities.front();
    auto emitter = entity.get<RectLightComponent>();
    emitter.halfHeight = Vec3f{0.0f};
    ASSERT_TRUE(hasInvalidArgument(entity.set(emitter)));

    RenderRequestBuilder before;
    before.setScene(**loaded);
    const Vec3f center{4, 5, 6};
    const auto moved = entity.get<Transform>().withPosition(center);
    ASSERT_TRUE(moved);
    ASSERT_TRUE(entity.set(*moved));
    emitter = entity.get<RectLightComponent>();
    emitter.radiance = Vec3f{0.0f};
    ASSERT_TRUE(entity.set(emitter));

    const auto original = before.build();
    ASSERT_TRUE(original);
    ASSERT_EQ(original->scene.rectLights.size(), 1u);
    EXPECT_EQ(original->scene.rectLights.front(), light);
    const auto current = RenderRequestBuilder{}.setScene(**loaded).build();
    ASSERT_TRUE(current);
    ASSERT_EQ(current->scene.rectLights.size(), 1u);
    EXPECT_EQ(current->scene.rectLights.front(), emitter.atPosition(center));
}

TEST(Scene, PointLightRequestsCapturePositionsWhenScenesAreCollected) {
    Scene scene;
    const PointLight light{
        .position = {1, 2, 3},
        .color = {0.25f, 0.5f, 1},
        .intensity = 2.0f,
        .range = 5.0f,
        .cone = SpotCone{
            .directionFrom = {0, -2, 0},
            .innerAngleDegrees = 15,
            .outerAngleDegrees = 25,
        },
    };
    const Vec3f movedPosition{3, 2, 1};
    const auto entity = scene.addPointLight(light);
    ASSERT_TRUE(entity);

    RenderRequestBuilder beforeMove;
    beforeMove.setScene(scene);
    const auto movedTransform =
        entity->get<Transform>().withPosition(movedPosition);
    ASSERT_TRUE(movedTransform);
    ASSERT_TRUE(entity->set(*movedTransform));
    RenderRequestBuilder afterMove;
    afterMove.setScene(scene);
    ASSERT_TRUE(entity->destroy());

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
    EXPECT_EQ(snapshot.cone, light.cone);

    const auto removed = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(removed);
    EXPECT_TRUE(removed->scene.pointLights.empty());
}

TEST(Scene, PointLightsShareEntityLifetimeAndRejectInvalidEdits) {
    Scene scene;
    EXPECT_TRUE(hasInvalidArgument(scene.addPointLight({.range = 0.0f})));
    EXPECT_TRUE(scene.entitiesWith<>().empty());

    const Vec3f position{1, 2, 3};
    const auto entity = scene.addPointLight({.position = position});
    ASSERT_TRUE(entity);
    EXPECT_EQ(scene.entitiesWith<>(), (std::vector{*entity}));
    const auto infinity = std::numeric_limits<f32>::infinity();
    const SpotCone invalidCones[] = {
        {.directionFrom = {0, 0, 0}},
        {.directionFrom = {0, infinity, 0}},
        {.innerAngleDegrees = -1, .outerAngleDegrees = 20},
        {.innerAngleDegrees = 20, .outerAngleDegrees = 20},
        {.innerAngleDegrees = 0, .outerAngleDegrees = 0.001f},
        {.innerAngleDegrees = 30, .outerAngleDegrees = 91},
    };
    for (const auto& cone : invalidCones) {
        EXPECT_TRUE(
            hasInvalidArgument(entity->set(PointLightComponent{.cone = cone}))
        );
    }
    EXPECT_FALSE(entity->get<PointLightComponent>().cone);
    EXPECT_TRUE(hasInvalidArgument(
        entity->get<Transform>().withPosition({0, infinity, 0})
    ));
    const auto transform = entity->read<Transform>();
    ASSERT_TRUE(transform);
    EXPECT_EQ(Vec3f{transform->entityToWorld()[3]}, position);

    ASSERT_TRUE(entity->destroy());
    const auto replacement = scene.addPointLight({});
    ASSERT_TRUE(replacement);
    EXPECT_NE(*replacement, *entity);
    EXPECT_TRUE(hasInvalidArgument(entity->set(Transform{})));
    EXPECT_TRUE(hasInvalidArgument(entity->destroy()));
}

TEST(
    Scene, PointLightExtractionRequiresATransformAndCanOutliveAModelComponent
) {
    Scene scene;
    const auto entity = scene.createEntity();
    const auto model = Model::create({{}});
    ASSERT_TRUE(entity && model);
    EXPECT_TRUE(hasInvalidArgument(
        entity->add<PointLightComponent>(PointLightComponent{.range = 0.0f})
    ));
    ASSERT_TRUE(entity->add<PointLightComponent>());
    ASSERT_TRUE(entity->add<ModelComponent>(*model));
    const auto missingTransform = entity->read<Transform>();
    ASSERT_FALSE(missingTransform);
    EXPECT_EQ(missingTransform.error().code(), ErrorCode::componentNotFound);
    const auto withoutTransform =
        RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(withoutTransform);
    EXPECT_TRUE(withoutTransform->scene.pointLights.empty());

    const auto pose = glm::scale(Mat4f{1.0f}, Vec3f{2.0f, 3.0f, 4.0f});
    ASSERT_TRUE(entity->add<Transform>(pose));
    const Vec3f position{1.0f, 2.0f, 3.0f};
    const auto moved = entity->get<Transform>().withPosition(position);
    ASSERT_TRUE(moved);
    ASSERT_TRUE(entity->set(*moved));
    const auto transform = entity->read<Transform>();
    ASSERT_TRUE(transform);
    EXPECT_EQ(transform->entityToWorld()[0], pose[0]);
    EXPECT_EQ(transform->entityToWorld()[1], pose[1]);
    EXPECT_EQ(transform->entityToWorld()[2], pose[2]);

    const auto removed = entity->remove<ModelComponent>();
    ASSERT_TRUE(removed && *removed);
    const auto lightOnly = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(lightOnly);
    ASSERT_EQ(lightOnly->scene.pointLights.size(), 1);
    EXPECT_EQ(lightOnly->scene.pointLights.front().position, position);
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
    ASSERT_TRUE(second->set(Transform{transform}));
    const auto third = scene.addModel(*model);
    ASSERT_TRUE(third);
    EXPECT_NE(*third, *first);
    EXPECT_TRUE(hasInvalidArgument(first->destroy()));
    EXPECT_TRUE(hasInvalidArgument(first->set(Transform{})));
    EXPECT_EQ(
        (scene.entitiesWith<Transform, ModelComponent>()),
        (std::vector{*second, *third})
    );
    const auto stored = second->read<Transform>();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->entityToWorld(), transform);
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
        *transform = Transform{Mat4f{2.0f}};
        const auto stored = first->read<Transform>();
        ASSERT_TRUE(stored);
        EXPECT_EQ(stored->entityToWorld(), Mat4f{1.0f});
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
    EXPECT_TRUE(hasInvalidArgument(scene.addModel({})));
    for (const auto value :
         {std::numeric_limits<f32>::quiet_NaN(),
          std::numeric_limits<f32>::infinity()}) {
        Mat4f invalid{1.0f};
        invalid[0][0] = value;
        EXPECT_TRUE(hasInvalidArgument(scene.addModel(*model, invalid)));
    }
    EXPECT_TRUE(scene.entitiesWith<>().empty());
    const auto entity = scene.addModel(*model);
    ASSERT_TRUE(entity);
    Mat4f invalid{1.0f};
    invalid[3][0] = std::numeric_limits<f32>::infinity();
    EXPECT_TRUE(hasInvalidArgument(entity->set(Transform{invalid})));
    EXPECT_TRUE(hasInvalidArgument(Entity{}.set(Transform{})));
    EXPECT_TRUE(hasInvalidArgument(Entity{}.destroy()));
    EXPECT_EQ(scene.entitiesWith<>(), (std::vector{*entity}));
    const auto stored = entity->read<Transform>();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->entityToWorld(), Mat4f{1.0f});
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
    const auto notYetAttached = first->find<Name>();
    ASSERT_TRUE(notYetAttached);
    EXPECT_EQ(*notYetAttached, nullptr);
    EXPECT_TRUE(hasInvalidArgument(first->set(Name{"Missing"})));

    ASSERT_TRUE(second->add<Name>("Second"));
    ASSERT_TRUE(first->add<Name>("First"));
    EXPECT_TRUE(hasInvalidArgument(first->add<Name>("Duplicate")));
    const auto originalName = first->read<Name>();
    ASSERT_TRUE(originalName);
    EXPECT_EQ(originalName->get(), "First");
    EXPECT_TRUE(hasInvalidArgument(first->add<ModelComponent>(ModelRef{})));
    ASSERT_TRUE(first->add<Transform>());
    EXPECT_EQ(scene.entitiesWith<Name>(), (std::vector{*first, *second}));
    const auto matches = std::as_const(scene).entitiesWith<Name, Transform>();
    ASSERT_EQ(matches, (std::vector{first->asReadOnly()}));

    const Name renamed{"Renamed"};
    ASSERT_TRUE(first->set(renamed));
    const auto updated = matches.front().find<Name>();
    ASSERT_TRUE(updated && *updated);
    EXPECT_EQ(*updated, &first->get<Name>());
    EXPECT_EQ((*updated)->get(), "Renamed");
    const auto removed = first->remove<Name>();
    ASSERT_TRUE(removed && *removed);
    const auto removedName = matches.front().read<Name>();
    ASSERT_FALSE(removedName);
    EXPECT_EQ(removedName.error().code(), ErrorCode::componentNotFound);
    const auto detached = matches.front().find<Name>();
    ASSERT_TRUE(detached);
    EXPECT_EQ(*detached, nullptr);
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
        ASSERT_TRUE(entity->set(Transform{Mat4f{2.0f}}));
        EXPECT_EQ(foreign->get<Transform>().entityToWorld(), Mat4f{1.0f});
    }
    EXPECT_EQ(expired, expiredView);
    const auto expiredModel = expired.read<ModelComponent>();
    ASSERT_FALSE(expiredModel);
    EXPECT_EQ(expiredModel.error().code(), kc::ErrorCode::invalidArgument);
    const auto expiredViewModel = expiredView.find<ModelComponent>();
    ASSERT_FALSE(expiredViewModel);
    EXPECT_EQ(expiredViewModel.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(hasInvalidArgument(expired.add<Name>("Expired")));
    EXPECT_TRUE(hasInvalidArgument(expired.remove<Name>()));
    EXPECT_TRUE(hasInvalidArgument(expired.destroy()));

    Scene replacement;
    const auto entity = replacement.createEntity();
    ASSERT_TRUE(entity);
    EXPECT_NE(expired, *entity);
}

TEST(Scene, EntityTransactionPublishesEditsTogetherInStagedOrder) {
    Scene scene;
    const Vec3f initialPosition{1.0f, 2.0f, 3.0f};
    const auto entity = scene.addPointLight({.position = initialPosition});
    ASSERT_TRUE(entity);
    const auto moved = glm::translate(Mat4f{1.0f}, Vec3f{3.0f, 2.0f, 1.0f});
    RenderRequestBuilder beforeCommit;

    ASSERT_TRUE(entity->transaction([&](EntityWriter& writer) {
        writer.set(Transform{moved});
        writer.remove<PointLightComponent>();
        writer.add<Name>("Draft");
        writer.remove<Name>();
        writer.add<Name>("Lantern");
        writer.set(Name{"Marker"});

        const auto name = entity->find<Name>();
        ASSERT_TRUE(name);
        EXPECT_EQ(*name, nullptr);
        beforeCommit.setScene(scene);
    }));

    EXPECT_EQ(entity->get<Transform>().entityToWorld(), moved);
    EXPECT_EQ(entity->get<Name>().get(), "Marker");
    const auto before = beforeCommit.build();
    ASSERT_TRUE(before);
    ASSERT_EQ(before->scene.pointLights.size(), 1);
    EXPECT_EQ(before->scene.pointLights.front().position, initialPosition);
    const auto after = RenderRequestBuilder{}.setScene(scene).build();
    ASSERT_TRUE(after);
    EXPECT_TRUE(after->scene.pointLights.empty());
}

TEST(Scene, InvalidTransactionKeepsTheFirstErrorAndDiscardsStagedChanges) {
    Scene scene;
    const auto entity = scene.addPointLight({});
    ASSERT_TRUE(entity);
    const auto moved = glm::translate(Mat4f{1.0f}, Vec3f{3.0f, 2.0f, 1.0f});

    const auto result = entity->transaction([&](EntityWriter& writer) {
        writer.set(Transform{moved});
        writer.remove<PointLightComponent>();
        writer.add<PointLightComponent>(PointLightComponent{.range = 0.0f});
        writer.set(Name{"Still missing"});
        writer.add<PointLightComponent>();
    });

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(result.error().message(), "Invalid point light");
    EXPECT_EQ(entity->get<Transform>().entityToWorld(), Mat4f{1.0f});
    EXPECT_FLOAT_EQ(entity->get<PointLightComponent>().range, 1.0f);
    ASSERT_TRUE(entity->add<Name>("Retry"));
}

TEST(Scene, ThrowingTransactionDiscardsChangesAndReleasesWriteGuard) {
    Scene scene;
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Name>("Live"));

    EXPECT_THROW(
        entity->transaction([&](EntityWriter& writer) {
            writer.set(Name{"Draft"});
            throw std::runtime_error("Failed callback");
        }),
        std::runtime_error
    );
    EXPECT_EQ(entity->get<Name>().get(), "Live");
    ASSERT_TRUE(entity->transaction([](EntityWriter& writer) {
        writer.set(Name{"Retry"});
    }));
    EXPECT_EQ(entity->get<Name>().get(), "Retry");
}

TEST(Scene, ReentrantMutationsAbortTheActiveTransaction) {
    Scene scene;
    const auto entity = scene.createEntity();
    const auto other = scene.createEntity();
    ASSERT_TRUE(entity && other);
    ASSERT_TRUE(entity->add<Name>("Live"));

    const auto verifyBlocked = [&](auto&& attempt) {
        const auto result = entity->transaction([&](EntityWriter& writer) {
            writer.set(Name{"Draft"});
            EXPECT_TRUE(hasInvalidArgument(attempt()));
        });
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(entity->get<Name>().get(), "Live");
    };

    verifyBlocked([&] { return scene.createEntity(); });
    verifyBlocked([&] { return other->add<Transform>(); });
    verifyBlocked([&] { return entity->set(Name{"Direct"}); });
    verifyBlocked([&] { return entity->remove<Name>(); });
    verifyBlocked([&] { return other->destroy(); });
    verifyBlocked([&] {
        return other->transaction([](EntityWriter&) {
            ADD_FAILURE() << "Nested callback must stay uncalled";
        });
    });
    EXPECT_EQ(scene.entitiesWith<>(), (std::vector{*entity, *other}));
}

TEST(Scene, ClosingDuringATransactionDiscardsTheEditAndExpiresHandles) {
    struct Retained {
        std::shared_ptr<int> value;
    };

    auto scene = std::make_unique<Scene>();
    const auto entity = scene->createEntity();
    ASSERT_TRUE(entity);
    auto value = std::make_shared<int>(17);
    const std::weak_ptr<int> weak = value;

    const auto result = entity->transaction([&](EntityWriter& writer) {
        writer.add<Retained>(std::move(value));
        scene.reset();
        EXPECT_TRUE(hasInvalidArgument(entity->find<Retained>()));
    });

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(weak.expired());
    EXPECT_TRUE(hasInvalidArgument(entity->find<Retained>()));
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
    EXPECT_TRUE(hasInvalidArgument(first->set(Health{10})));
    EXPECT_TRUE(scene.entitiesWith<Health>().empty());

    ASSERT_TRUE(second->add<Health>(20));
    ASSERT_TRUE(first->add<Health>(10));
    ASSERT_TRUE(first->add<Transform>());
    EXPECT_TRUE(hasInvalidArgument(first->add<Health>(99)));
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

    EXPECT_THROW(
        entity->transaction([](EntityWriter& writer) {
            writer.add<Name>("Draft");
            writer.set(Health{-1});
        }),
        std::runtime_error
    );
    EXPECT_TRUE(scene.entitiesWith<Name>().empty());
    EXPECT_EQ(entity->get<Health>().current, 10);

    ASSERT_TRUE(entity->set(Health{20}));
    const auto updated = entity->read<Health>();
    ASSERT_TRUE(updated);
    EXPECT_EQ(updated->current, 20);
}

TEST(Scene, CapturesAndReplacesDiffuseIrradiance) {
    Scene scene;
    DiffuseIrradiance irradiance;
    irradiance.coefficients[0] = Vec3f{1.0f, 2.0f, 3.0f};
    ASSERT_TRUE(scene.setDiffuseIrradiance(irradiance));

    RenderRequestBuilder builder;
    builder.setScene(scene);
    irradiance.coefficients[0].x = std::numeric_limits<f32>::infinity();
    EXPECT_TRUE(hasInvalidArgument(scene.setDiffuseIrradiance(irradiance)));
    EXPECT_EQ(scene.diffuseIrradiance().coefficients[0], Vec3f(1, 2, 3));
    ASSERT_TRUE(scene.clearDiffuseIrradiance());

    const auto captured = builder.build();
    ASSERT_TRUE(captured);
    EXPECT_EQ(
        captured->scene.diffuseIrradiance.coefficients[0], Vec3f(1, 2, 3)
    );
    const auto replaced = builder.setScene(scene).build();
    ASSERT_TRUE(replaced);
    for (const auto& coefficient :
         replaced->scene.diffuseIrradiance.coefficients) {
        EXPECT_EQ(coefficient, Vec3f(0));
    }
}

}  // namespace
