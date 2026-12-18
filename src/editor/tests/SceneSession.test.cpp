#include "scene/SceneSession.hh"

#include <gtest/gtest.h>

#include <QTemporaryDir>
#include <kcore/io/FileSystem.hh>
#include <limits>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

#include "ModelFixture.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "project/ProjectAssets.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/scene/RenderRequestBuilder.hh"
#include "starlight/scene/SceneSerializer.hh"

namespace sl::editor {
namespace {

TEST(SceneSession, PreservesAuthoredDirectionsAndImmutableRequests) {
    SceneSession session;
    ASSERT_TRUE(session.addEntity());
    const auto entity = *session.selectedEntity();
    const auto missing = session.setDirectionalLight(entity, {});
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    auto values = *session.directionalLightValues(entity);
    EXPECT_EQ(values.elevationDegrees(), 90);
    EXPECT_EQ(values.azimuthDegrees(), 0);
    ASSERT_TRUE(values.setAnglesDegrees(0, 0));
    EXPECT_EQ(values.directionTo(), Vec3f(0, 0, 1));
    ASSERT_TRUE(values.setAnglesDegrees(-270, -90));
    EXPECT_EQ(values.directionTo(), Vec3f(0, -1, 0));
    ASSERT_TRUE(session.setDirectionalLight(entity, values));
    ASSERT_TRUE(session.addEntity());
    EXPECT_FALSE(session.setDirectionalLight(entity, {}));
    ASSERT_TRUE(session.selectEntity(entity));
    values = *session.directionalLightValues(entity);
    EXPECT_EQ(values.azimuthDegrees(), 90);
    ASSERT_TRUE(values.setAnglesDegrees(values.azimuthDegrees(), 0));
    EXPECT_NEAR(glm::distance(values.directionTo(), Vec3f(1, 0, 0)), 0, 1e-6);
    EXPECT_FALSE(values.setAnglesDegrees(1, 91));

    const Vec3f source{1, 2, -3};
    auto original = DirectionalLightValues::fromLight({.directionTo = source});
    ASSERT_TRUE(session.setDirectionalLight(entity, original));
    const auto before =
        RenderRequestBuilder{}.setScene(session.scene()).build();
    ASSERT_TRUE(before);
    ASSERT_EQ(before->scene.directionalLights.size(), 1u);
    ASSERT_TRUE(session.setDirectionalLight(entity, values));
    original.intensity = 3;
    ASSERT_TRUE(session.setDirectionalLight(entity, original));
    const auto after = RenderRequestBuilder{}.setScene(session.scene()).build();
    ASSERT_TRUE(after);
    ASSERT_EQ(after->scene.directionalLights.size(), 1u);
    EXPECT_EQ(after->scene.directionalLights.front()->directionTo, source);
    EXPECT_EQ(after->scene.directionalLights.front()->intensity, 3);
    EXPECT_EQ(before->scene.directionalLights.front()->intensity, 1);
    original.intensity = -1;
    EXPECT_FALSE(session.setDirectionalLight(entity, original));
    EXPECT_EQ(session.directionalLightValues(entity)->intensity, 3);
}

TEST(SceneSession, ValidatesShadowProjectionBeforePublishingPointOrTransform) {
    SceneSession session;
    ASSERT_TRUE(session.addEntity());
    const auto entity = *session.selectedEntity();
    EXPECT_FALSE(session.setPointLight(entity, {}));
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    auto light = entity.get<PointLightComponent>();
    light.range = ForwardPointShadowSettings{}.nearPlane;
    ASSERT_TRUE(session.setPointLight(entity, light));
    const auto before =
        RenderRequestBuilder{}.setScene(session.scene()).build();
    ASSERT_TRUE(before);
    light.castsShadows = true;
    const auto rejected = session.setPointLight(entity, light);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(entity.get<PointLightComponent>().castsShadows);
    light.range = 2;
    ASSERT_TRUE(session.setPointLight(entity, light));
    light.range = 0.01f;
    EXPECT_FALSE(session.setPointLight(entity, light));
    EXPECT_EQ(entity.get<PointLightComponent>().range, 2);
    TransformValues values;
    values.position.x = std::numeric_limits<f32>::max();
    EXPECT_FALSE(session.setTransform(entity, values));
    EXPECT_EQ(session.transformValues(entity), TransformValues{});
    EXPECT_EQ(entity.get<Transform>().entityToWorld, Mat4f(1));
    values.position = {1, 2, 3};
    ASSERT_TRUE(session.setTransform(entity, values));
    const auto after = RenderRequestBuilder{}.setScene(session.scene()).build();
    ASSERT_TRUE(after);
    ASSERT_EQ(after->scene.pointLights.size(), 1u);
    ASSERT_EQ(before->scene.pointLights.size(), 1u);
    EXPECT_EQ(after->scene.pointLights.front().position, values.position);
    EXPECT_TRUE(after->scene.pointLights.front().castsShadows);
    EXPECT_FALSE(before->scene.pointLights.front().castsShadows);
    ASSERT_TRUE(session.addEntity());
    EXPECT_FALSE(session.setPointLight(entity, {}));
}

TEST(SceneSession, StartsEmptyAndAddsIdentityTransforms) {
    SceneSession session;
    EXPECT_TRUE(session.entities().empty());
    EXPECT_FALSE(session.selectedEntity());
    EXPECT_TRUE(
        std::holds_alternative<ClearBackground>(session.scene().background())
    );
    EXPECT_EQ(
        session.scene().diffuseIrradiance().coefficients,
        DiffuseIrradiance{}.coefficients
    );

    ASSERT_TRUE(session.addEntity());
    const auto first = session.selectedEntity();
    ASSERT_TRUE(first);
    EXPECT_FALSE(first->read<Transform>());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    EXPECT_EQ(first->get<Transform>().entityToWorld, Mat4f{1.0f});
    const auto duplicate = session.addComponent(ComponentKind::transform);
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.error().code(), kc::ErrorCode::invalidArgument);

    ASSERT_TRUE(session.addEntity());
    const auto second = session.selectedEntity();
    ASSERT_TRUE(second);
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    EXPECT_EQ(second->get<Transform>().entityToWorld, Mat4f{1.0f});
    EXPECT_TRUE(second->read<PointLightComponent>());
    EXPECT_EQ(first->get<Transform>().entityToWorld, Mat4f{1.0f});
}

TEST(SceneSession, CommitsAuthoredTransformValuesWithTheSceneMatrix) {
    SceneSession session;
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto first = *session.selectedEntity();
    EXPECT_FALSE(session.transformValues(first));
    const auto missingTransform = session.setTransform(first, {});
    ASSERT_FALSE(missingTransform);
    EXPECT_EQ(missingTransform.error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    EXPECT_EQ(session.transformValues(first), TransformValues{});

    const TransformValues values{
        .position = {2, 3, 4},
        .rotationDegrees = {0, 0, 90},
        .scale = {-2, 3, 4}
    };
    ASSERT_TRUE(session.setTransform(first, values));
    EXPECT_EQ(session.transformValues(first), values);
    const auto matrix = first.get<Transform>().entityToWorld;
    const auto point = matrix * Vec4f{1, 0, 0, 1};
    EXPECT_NEAR(point.x, 2.0f, 1.0e-5f);
    EXPECT_NEAR(point.y, 1.0f, 1.0e-5f);
    EXPECT_NEAR(point.z, 4.0f, 1.0e-5f);

    auto invalid = values;
    invalid.scale.y = 0;
    const auto zeroScale = session.setTransform(first, invalid);
    ASSERT_FALSE(zeroScale);
    EXPECT_EQ(zeroScale.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(first.get<Transform>().entityToWorld, matrix);
    EXPECT_EQ(session.transformValues(first), values);

    invalid = values;
    invalid.rotationDegrees.x = std::numeric_limits<f32>::infinity();
    const auto infiniteRotation = session.setTransform(first, invalid);
    ASSERT_FALSE(infiniteRotation);
    EXPECT_EQ(infiniteRotation.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(first.get<Transform>().entityToWorld, matrix);
    EXPECT_EQ(session.transformValues(first), values);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto second = *session.selectedEntity();
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    EXPECT_EQ(session.transformValues(second), TransformValues{});
    const auto unselected = session.setTransform(first, {});
    ASSERT_FALSE(unselected);
    EXPECT_EQ(unselected.error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_TRUE(session.selectEntity(first));
    EXPECT_EQ(session.transformValues(first), values);
    EXPECT_EQ(first.get<Transform>().entityToWorld, matrix);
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
    EXPECT_EQ(session.selectedEntity(), selected);
    EXPECT_FALSE(selected->read<Transform>());
    EXPECT_FALSE(selected->read<PointLightComponent>());
    EXPECT_FALSE(selected->read<ModelComponent>());

    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    EXPECT_TRUE(selected->read<DirectionalLightComponent>());
    EXPECT_FALSE(selected->read<Transform>());
}

class SceneModels : public testing::Test {
   protected:
    QTemporaryDir directory;
    Config config;
    test::TestAssetRenderer renderer{4};
    std::unique_ptr<AssetSystem> assets;
    std::unique_ptr<ProjectAssets> catalog;
    int lookups{0};

    void SetUp() override {
        ASSERT_TRUE(directory.isValid());
        config.paths.assets = kc::Path{directory.path().toStdString()};
        const auto shader =
            kc::Path::join(config.paths.assets, test::testModelShader);
        const kc::FileSystem files;
        ASSERT_TRUE(test::ShaderFixture::write(shader));
        const auto root = kc::Path::join(config.paths.assets, "project");
        ASSERT_TRUE(files.createDirectory(root));
        catalog = std::make_unique<ProjectAssets>(root);
        assets = std::make_unique<AssetSystem>(config, renderer.proxy());
    }

    SceneModelLoading loading() {
        return SceneModelLoading{
            *assets,
            [this](const AssetGuid& guid) {
                ++lookups;
                return catalog->resolve(guid);
            },
            test::testModelShader
        };
    }

    kc::Path projectFile(const Str& path) const {
        return kc::Path::join(
            kc::Path::join(config.paths.assets, "project"), path
        );
    }
};

TEST_F(SceneModels, SharesProjectModelsAndRetiresOnlyTheLastAssignment) {
    ASSERT_TRUE(test::ModelFixture::write(projectFile("ship/ship.gltf")));
    catalog->refresh();
    const auto entry = catalog->findByPath("ship/ship.gltf");
    ASSERT_TRUE(entry);
    std::vector<int> lookupOrder;
    auto parameters = loading();
    parameters.lookup = [resolve = std::move(parameters.lookup), &lookupOrder,
                         sequence = 0](const AssetGuid& guid) mutable {
        lookupOrder.push_back(++sequence);
        return resolve(guid);
    };
    SceneSession session{{}, std::move(parameters)};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto first = *session.selectedEntity();
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const TransformValues authored{
        .position = {2, 0, 0},
        .rotationDegrees = {10, 20, 30},
        .scale = {1, 2, 3}
    };
    ASSERT_TRUE(session.setTransform(first, authored));
    ASSERT_TRUE(session.addModel(first, entry->guid));
    EXPECT_EQ(lookups, 1);
    EXPECT_EQ(session.modelSource(first), ModelSource{entry->guid});
    EXPECT_EQ(session.transformValues(first), authored);
    const auto duplicate = session.addModel(first, PrimitiveShape::cube);
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.error().code(), kc::ErrorCode::invalidArgument);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto second = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(second, entry->guid));
    EXPECT_EQ(lookups, 2);
    EXPECT_EQ(lookupOrder, (std::vector{1, 2}));
    EXPECT_EQ(
        second.get<ModelComponent>().model, first.get<ModelComponent>().model
    );
    EXPECT_EQ(second.get<Transform>().entityToWorld, Mat4f{1.0f});
    EXPECT_TRUE(
        first.get<ModelComponent>().model->nodes().front().name.empty()
    );
    const auto output = kc::Path::join(config.paths.assets, "result.scene");
    const auto saved = SceneSerializer{*assets, loading().lookup}.save(
        session.scene(), output
    );
    ASSERT_TRUE(saved) << saved.error().message();
    const auto file = kc::FileSystem{}.readFile(output);
    ASSERT_TRUE(file);
    EXPECT_TRUE(file->contains(entry->guid.text()));
    EXPECT_FALSE(file->contains("ship.gltf"));

    ASSERT_TRUE(session.selectEntity(first));
    ASSERT_TRUE(session.setModel(first, PrimitiveShape::cube));
    EXPECT_EQ(session.transformValues(first), authored);
    EXPECT_TRUE(session.scene().resources().findModel(entry->guid));
    ASSERT_TRUE(session.selectEntity(second));
    ASSERT_TRUE(session.setModel(second, PrimitiveShape::sphere));
    EXPECT_FALSE(session.scene().resources().findModel(entry->guid));
    EXPECT_EQ(session.scene().resources().descriptions().size(), 2u);
    EXPECT_EQ(session.modelSource(first), ModelSource{PrimitiveShape::cube});
    EXPECT_EQ(session.modelSource(second), ModelSource{PrimitiveShape::sphere});
    const auto cube = session.scene().resources().model("builtin/cube");
    const auto sphere = session.scene().resources().model("builtin/sphere");
    ASSERT_TRUE(cube && sphere);
    EXPECT_EQ(*cube, first.get<ModelComponent>().model);
    EXPECT_EQ(*sphere, second.get<ModelComponent>().model);
    EXPECT_EQ((*cube)->nodes().front().name, "Cube");
    EXPECT_EQ((*sphere)->nodes().front().name, "Sphere");
}

TEST_F(SceneModels, RejectsMissingInvalidAndFailedModelsAndAllowsRetry) {
    ASSERT_TRUE(test::ModelFixture::write(projectFile("valid/valid.glb")));
    ASSERT_TRUE(test::ModelFixture::write(projectFile("missing/missing.gltf")));
    ASSERT_TRUE(kc::FileSystem{}.remove(projectFile("missing/mesh.bin")));
    ASSERT_TRUE(
        kc::FileSystem{}.writeFile(projectFile("invalid.glb"), "not a model")
    );
    catalog->refresh();
    const auto valid = catalog->findByPath("valid/valid.glb");
    const auto invalid = catalog->findByPath("invalid.glb");
    const auto missing = catalog->findByPath("missing/missing.gltf");
    ASSERT_TRUE(valid && invalid && missing);
    SceneSession session{{}, loading()};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto entity = *session.selectedEntity();
    const auto unknown = AssetGuid::parse("0123456789abcdef0123456789abcdef");
    ASSERT_TRUE(unknown);
    for (const auto& [guid, code] :
         {std::pair{*unknown, kc::ErrorCode::invalidArgument},
          std::pair{invalid->guid, kc::ErrorCode::invalidArgument},
          std::pair{missing->guid, kc::ErrorCode::fileNotFound}}) {
        const auto rejected = session.addModel(entity, guid);
        ASSERT_FALSE(rejected);
        EXPECT_EQ(rejected.error().code(), code);
        EXPECT_FALSE(entity.read<ModelComponent>());
        EXPECT_FALSE(entity.read<Transform>());
        EXPECT_TRUE(session.scene().resources().descriptions().empty());
    }

    ASSERT_TRUE(session.addModel(entity, PrimitiveShape::cube));
    const auto matrix = entity.get<Transform>().entityToWorld;
    renderer.failNextPrimitive();
    const auto failedUpload = session.setModel(entity, valid->guid);
    ASSERT_FALSE(failedUpload);
    EXPECT_EQ(failedUpload.error().code(), ErrorCode::deviceOperationFailed);
    EXPECT_EQ(session.modelSource(entity), ModelSource{PrimitiveShape::cube});
    EXPECT_EQ(entity.get<Transform>().entityToWorld, matrix);
    EXPECT_EQ(session.scene().resources().descriptions().size(), 1u);
    ASSERT_TRUE(session.setModel(entity, valid->guid));
    EXPECT_EQ(session.modelSource(entity), ModelSource{valid->guid});
    ASSERT_TRUE(kc::FileSystem{}.remove(projectFile("valid/valid.glb")));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto second = *session.selectedEntity();
    const auto removedSource = session.addModel(second, valid->guid);
    ASSERT_FALSE(removedSource);
    EXPECT_EQ(removedSource.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_FALSE(second.read<Transform>());
    EXPECT_FALSE(second.read<ModelComponent>());
    const auto unselected = session.setModel(entity, PrimitiveShape::sphere);
    ASSERT_FALSE(unselected);
    EXPECT_EQ(unselected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(entity.read<ModelComponent>());
}

TEST_F(SceneModels, DiscardsCandidateWhenSelectionChangesDuringLookup) {
    ASSERT_TRUE(test::ModelFixture::write(projectFile("ship.glb")));
    catalog->refresh();
    const auto entry = catalog->findByPath("ship.glb");
    ASSERT_TRUE(entry);
    SceneSession* active = nullptr;
    Opt<EntityView> redirected;
    auto parameters = loading();
    const auto resolve = parameters.lookup;
    parameters.lookup = [&](const AssetGuid& guid) -> Result<kc::Path> {
        if (auto changed = active->selectEntity(redirected); not changed) {
            return Error::unexpected(changed.error());
        }
        return resolve(guid);
    };
    SceneSession session{{}, std::move(parameters)};
    active = &session;
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto first = *session.selectedEntity();
    ASSERT_TRUE(session.addEntity());
    redirected = session.selectedEntity();
    ASSERT_TRUE(redirected);
    ASSERT_TRUE(session.selectEntity(first));
    const auto rejected = session.addModel(first, entry->guid);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(session.selectedEntity(), redirected);
    EXPECT_FALSE(first.read<ModelComponent>());
    EXPECT_FALSE(redirected->read<ModelComponent>());
    EXPECT_TRUE(session.scene().resources().descriptions().empty());
}

TEST_F(SceneModels, RepeatedReplacementsReleaseResources) {
    SceneSession session{{}, loading()};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto entity = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(entity, PrimitiveShape::cube));
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(session.setModel(
            entity, i % 2 == 0 ? PrimitiveShape::sphere : PrimitiveShape::cube
        ));
        EXPECT_EQ(session.scene().resources().descriptions().size(), 1u);
    }
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_EQ(renderer.textureCount(), 1u);
    EXPECT_EQ(renderer.primitiveCount(), 1u);
}

TEST(SceneSession, ReportsUnavailableModelLoadingWithoutAffectingTransforms) {
    SceneSession session;
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto entity = *session.selectedEntity();
    const auto unavailable = session.canAddModel();
    ASSERT_FALSE(unavailable);
    EXPECT_EQ(unavailable.error().code(), kc::ErrorCode::invalidArgument);
    const auto rejected = session.addModel(entity, PrimitiveShape::cube);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(entity.read<ModelComponent>());
    EXPECT_FALSE(entity.read<Transform>());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(session.setTransform(entity, {.position = {1, 2, 3}}));
    EXPECT_EQ(
        Vec3f(entity.get<Transform>().entityToWorld[3]), (Vec3f{1, 2, 3})
    );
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
