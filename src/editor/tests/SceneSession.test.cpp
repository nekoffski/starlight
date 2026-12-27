#include "scene/SceneSession.hh"

#include <gtest/gtest.h>

#include <QTemporaryDir>
#include <kcore/io/FileSystem.hh>
#include <kcore/serialization/Json.hh>
#include <limits>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

#include "ModelFixture.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "project/Project.hh"
#include "project/ProjectAssets.hh"
#include "project/ProjectScenes.hh"
#include "scene/SceneDocument.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/scene/RenderRequestBuilder.hh"
#include "starlight/scene/SceneSerializer.hh"
#include "viewport/ViewportPicker.hh"

namespace sl::editor {
namespace {

constexpr f32 defaultNearPlane = ForwardPointShadowSettings{}.nearPlane;

TEST(SceneSession, AdvancesRevisionOnlyForCommittedChanges) {
    SceneSession session{defaultNearPlane};
    std::vector<u64> edits;
    QObject::connect(&session, &SceneSession::sceneEdited, [&] {
        edits.push_back(session.revision());
    });
    QObject::connect(&session, &SceneSession::entitiesChanged, [&] {
        EXPECT_EQ(session.revision(), 1u);
        EXPECT_EQ(session.entities().size(), 1u);
    });
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto target = *session.selectedEntity();
    ASSERT_TRUE(session.selectEntity({}));
    ASSERT_TRUE(session.selectEntity(target));
    EXPECT_EQ(session.revision(), 1u);
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    ASSERT_TRUE(session.setTransform(target, {}));
    ASSERT_TRUE(
        session.setPointLight(target, target.get<PointLightComponent>())
    );
    const auto zeroScale = session.setTransform(target, {.scale = {0, 1, 1}});
    ASSERT_FALSE(zeroScale);
    EXPECT_EQ(zeroScale.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(session.revision(), 3u);
    auto direction = session.directionalLightValues(target);
    ASSERT_TRUE(direction);
    ASSERT_TRUE(direction->setAnglesDegrees(73, 90));
    ASSERT_TRUE(session.setDirectionalLight(target, *direction));
    ASSERT_TRUE(session.setDirectionalLight(target, *direction));
    ASSERT_TRUE(session.setTransform(target, {.rotationDegrees = {360, 0, 0}}));
    EXPECT_EQ(edits, (std::vector<u64>{1, 2, 3, 4, 5}));
}

TEST(SceneSession, PreservesAuthoredDirectionsAndImmutableRequests) {
    SceneSession session{defaultNearPlane};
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

TEST(
    SceneSession,
    ValidatesConfiguredShadowProjectionBeforePublishingPointOrTransform
) {
    constexpr f32 nearPlane = 0.25f;
    SceneSession session{nearPlane};
    ASSERT_TRUE(session.addEntity());
    const auto entity = *session.selectedEntity();
    EXPECT_FALSE(session.setPointLight(entity, {}));
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    auto light = entity.get<PointLightComponent>();
    light.range = nearPlane;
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
    light.range = 0.1f;
    EXPECT_FALSE(session.setPointLight(entity, light));
    EXPECT_EQ(entity.get<PointLightComponent>().range, 2);
    TransformValues values;
    values.position.x = std::numeric_limits<f32>::max();
    EXPECT_FALSE(session.setTransform(entity, values));
    EXPECT_EQ(session.transformValues(entity), TransformValues{});
    EXPECT_EQ(entity.get<Transform>().entityToWorld(), Mat4f(1));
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

TEST(SceneSession, ScopesPreviewAndPublishesOnlyChangedCommits) {
    SceneSession session{0.25f};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto selected = session.selectedEntity();
    ASSERT_TRUE(selected);
    const auto entity = *selected;
    const auto initial = entity.get<Transform>();
    const auto revision = session.revision();

    int edits = 0;
    QObject::connect(&session, &SceneSession::sceneEdited, [&] {
        ++edits;
        const auto reentrant = session.beginTransformPreview(entity);
        EXPECT_FALSE(reentrant);
        if (not reentrant) {
            EXPECT_EQ(reentrant.error().code(), kc::ErrorCode::invalidArgument);
        }
    });

    const TransformValues moved{.position = {2, 0, 0}};
    {
        auto preview = session.beginTransformPreview(entity);
        ASSERT_TRUE(preview);
        auto owner = std::move(*preview);
        ASSERT_TRUE(owner.update(moved));

        const auto zeroScale = owner.update({.scale = {0, 1, 1}});
        ASSERT_FALSE(zeroScale);
        EXPECT_EQ(zeroScale.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(session.transformValues(entity), moved);

        const auto addition = session.addEntity();
        ASSERT_FALSE(addition);
        EXPECT_EQ(addition.error().code(), kc::ErrorCode::invalidArgument);

        const auto deselection = session.selectEntity({});
        ASSERT_FALSE(deselection);
        EXPECT_EQ(deselection.error().code(), kc::ErrorCode::invalidArgument);

        const auto nested = session.beginTransformPreview(entity);
        ASSERT_FALSE(nested);
        EXPECT_EQ(nested.error().code(), kc::ErrorCode::invalidArgument);
    }
    EXPECT_EQ(session.selectedEntity(), selected);
    EXPECT_EQ(session.revision(), revision);
    EXPECT_EQ(entity.get<Transform>(), initial);

    auto preview = session.beginTransformPreview(entity);
    ASSERT_TRUE(preview);
    ASSERT_TRUE(preview->update(moved));
    ASSERT_TRUE(preview->update({}));
    preview->commit();
    EXPECT_EQ(session.revision(), revision);

    auto changed = session.beginTransformPreview(entity);
    ASSERT_TRUE(changed);
    ASSERT_TRUE(changed->update(moved));
    changed->commit();
    EXPECT_EQ(session.revision(), revision + 1);
    EXPECT_EQ(edits, 1);
}

TEST(SceneSession, StartsEmptyAndAddsIdentityTransforms) {
    SceneSession session{defaultNearPlane};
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
    EXPECT_EQ(first->get<Transform>().entityToWorld(), Mat4f{1.0f});
    const auto duplicate = session.addComponent(ComponentKind::transform);
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.error().code(), kc::ErrorCode::invalidArgument);

    ASSERT_TRUE(session.addEntity());
    const auto second = session.selectedEntity();
    ASSERT_TRUE(second);
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    EXPECT_EQ(second->get<Transform>().entityToWorld(), Mat4f{1.0f});
    EXPECT_TRUE(second->read<PointLightComponent>());
    EXPECT_EQ(first->get<Transform>().entityToWorld(), Mat4f{1.0f});
}

TEST(SceneSession, CommitsAuthoredTransformValuesWithTheSceneMatrix) {
    SceneSession session{defaultNearPlane};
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
    const auto matrix = first.get<Transform>().entityToWorld();
    const auto point = matrix * Vec4f{1, 0, 0, 1};
    EXPECT_NEAR(point.x, 2.0f, 1.0e-5f);
    EXPECT_NEAR(point.y, 1.0f, 1.0e-5f);
    EXPECT_NEAR(point.z, 4.0f, 1.0e-5f);

    auto invalid = values;
    invalid.scale.y = 0;
    const auto zeroScale = session.setTransform(first, invalid);
    ASSERT_FALSE(zeroScale);
    EXPECT_EQ(zeroScale.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(first.get<Transform>().entityToWorld(), matrix);
    EXPECT_EQ(session.transformValues(first), values);

    invalid = values;
    invalid.scale.x = 1e-39f;
    const auto tinyScale = session.setTransform(first, invalid);
    ASSERT_FALSE(tinyScale);
    EXPECT_EQ(tinyScale.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(session.transformValues(first), values);

    invalid = values;
    invalid.rotationDegrees.x = std::numeric_limits<f32>::infinity();
    const auto infiniteRotation = session.setTransform(first, invalid);
    ASSERT_FALSE(infiniteRotation);
    EXPECT_EQ(infiniteRotation.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(first.get<Transform>().entityToWorld(), matrix);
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
    EXPECT_EQ(first.get<Transform>().entityToWorld(), matrix);
}

TEST(SceneSession, RejectsUnavailableComponentsWithoutLeavingPartialEdits) {
    Config::Renderer limits;
    limits.maxPointLights = 1;
    SceneSession session{defaultNearPlane, limits};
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

    SceneAssetLoadContext assetLoadContext() {
        return SceneAssetLoadContext{
            *assets,
            [this](const AssetGuid& guid, AssetKind expected) {
                ++lookups;
                return catalog->resolve(guid, expected);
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

TEST_F(SceneModels, AuthorsCustomBoxesAndPreservesThemOnModelReplacement) {
    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
    ASSERT_TRUE(session.addEntity());
    const auto target = session.selectedEntity();
    ASSERT_TRUE(target);
    ASSERT_TRUE(session.addComponent(ComponentKind::boundingBox));
    EXPECT_TRUE(target->read<Transform>());
    EXPECT_TRUE(
        std::holds_alternative<CustomBounds>(
            target->get<BoundingBoxComponent>().source
        )
    );

    const BoundingBoxComponent custom{CustomBounds{{1, 0, 0}, {2, 3, 4}}};
    ASSERT_TRUE(session.setBoundingBox(*target, custom));
    const auto revision = session.revision();

    const auto missingModel =
        session.setBoundingBox(*target, BoundingBoxComponent{});
    ASSERT_FALSE(missingModel);
    EXPECT_EQ(missingModel.error().code(), kc::ErrorCode::invalidArgument);
    const auto invalidBounds = session.setBoundingBox(
        *target, BoundingBoxComponent{CustomBounds{{0, 0, 0}, {-1, 1, 1}}}
    );
    ASSERT_FALSE(invalidBounds);
    EXPECT_EQ(invalidBounds.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(session.revision(), revision);

    ASSERT_TRUE(session.addModel(*target, PrimitiveShape::cube));
    EXPECT_EQ(target->get<BoundingBoxComponent>(), custom);
    ASSERT_TRUE(session.setModel(*target, PrimitiveShape::sphere));
    EXPECT_EQ(target->get<BoundingBoxComponent>(), custom);
    ASSERT_TRUE(session.setBoundingBox(*target, BoundingBoxComponent{}));
    EXPECT_TRUE(
        std::holds_alternative<ModelBounds>(
            target->get<BoundingBoxComponent>().source
        )
    );

    ASSERT_TRUE(session.addEntity());
    const auto staleTarget = session.setBoundingBox(*target, custom);
    ASSERT_FALSE(staleTarget);
    EXPECT_EQ(staleTarget.error().code(), kc::ErrorCode::invalidArgument);
}

TEST_F(SceneModels, PicksVisibleSurfacesAndKeepsIneligibleOccluders) {
    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
    ASSERT_TRUE(session.addEntity());
    const auto back = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(back, PrimitiveShape::cube));
    ASSERT_TRUE(session.setBoundingBox(
        back, BoundingBoxComponent{CustomBounds{{0, 0, 1}, {1, 1, 1}}}
    ));
    ASSERT_TRUE(session.addEntity());
    const auto front = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(front, PrimitiveShape::sphere));
    ASSERT_TRUE(session.setTransform(
        front, {.position = {0, 0, 1.5f}, .scale = {0.5f, 0.5f, 0.5f}}
    ));
    const auto click = [&](f32 coordinate) {
        return ViewportPicker::selectAt(
            session, {{coordinate, coordinate, 4}, {coordinate, coordinate, -4}}
        );
    };
    ASSERT_TRUE(click(0));
    EXPECT_EQ(session.selectedEntity(), front);
    ASSERT_TRUE(click(0.45f));
    EXPECT_EQ(session.selectedEntity(), back);
    ASSERT_TRUE(click(0.8f));
    EXPECT_FALSE(session.selectedEntity());

    ASSERT_TRUE(session.selectEntity(front));
    ASSERT_TRUE(session.setBoundingBox(
        front, BoundingBoxComponent{CustomBounds{{0, 0, 0}, {0.1f, 0.1f, 0.1f}}}
    ));
    ASSERT_TRUE(click(0));
    EXPECT_EQ(session.selectedEntity(), front);
    ASSERT_TRUE(click(0.2f));
    EXPECT_FALSE(session.selectedEntity());

    ASSERT_TRUE(session.addEntity());
    const auto light = *session.selectedEntity();
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.addComponent(ComponentKind::boundingBox));
    ASSERT_TRUE(session.setTransform(light, {.position = {0, 0, 3}}));
    ASSERT_TRUE(click(0));
    EXPECT_EQ(session.selectedEntity(), light);
    ASSERT_TRUE(session.setTransform(light, {.position = {0, 0, -2}}));
    ASSERT_TRUE(click(0));
    EXPECT_EQ(session.selectedEntity(), front);
    ASSERT_TRUE(session.setTransform(front, {.position = {3, 0, 0}}));
    ASSERT_TRUE(click(0));
    EXPECT_EQ(session.selectedEntity(), back);
}

TEST_F(SceneModels, SharesProjectModelsAndRetiresOnlyTheLastAssignment) {
    ASSERT_TRUE(test::ModelFixture::write(projectFile("ship/ship.gltf")));
    catalog->refresh();
    const auto entry = catalog->findByPath("ship/ship.gltf");
    ASSERT_TRUE(entry);
    std::vector<int> lookupOrder;
    auto parameters = assetLoadContext();
    parameters.lookup =
        [resolve = std::move(parameters.lookup), &lookupOrder,
         sequence = 0](const AssetGuid& guid, AssetKind expected) mutable {
            lookupOrder.push_back(++sequence);
            return resolve(guid, expected);
        };
    SceneSession session{defaultNearPlane, {}, std::move(parameters)};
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
    EXPECT_EQ(second.get<Transform>().entityToWorld(), Mat4f{1.0f});
    EXPECT_TRUE(
        first.get<ModelComponent>().model->nodes().front().name.empty()
    );
    const auto output = kc::Path::join(config.paths.assets, "result.scene");
    const auto saved = SceneSerializer::save(session.scene(), output);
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
    const auto revision = session.revision();
    QObject::connect(&session, &SceneSession::componentsChanged, [&] {
        EXPECT_EQ(session.revision(), revision + 1);
        EXPECT_FALSE(session.scene().resources().findModel(entry->guid));
    });
    ASSERT_TRUE(session.setModel(second, PrimitiveShape::sphere));
    ASSERT_TRUE(session.setModel(second, PrimitiveShape::sphere));
    EXPECT_EQ(session.revision(), revision + 1);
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

TEST_F(
    SceneModels,
    OpensProjectModelsInTheSameSessionAndRejectsStaleLookupDecisions
) {
    ASSERT_TRUE(test::ModelFixture::write(projectFile("ship/ship.gltf")));
    catalog->refresh();
    const auto entry = catalog->findByPath("ship/ship.gltf");
    ASSERT_TRUE(entry);
    auto project = Project::create(directory.path(), "Document");
    ASSERT_TRUE(project);
    ProjectScenes scenes{project->rootDirectory().toStdString()};
    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
    bool editDuringLookup = false;
    bool attemptedReplacement = false;
    SceneDocument* current = nullptr;
    auto lookup = [&](const AssetGuid& guid,
                      AssetKind expected) -> Result<kc::Path> {
        if (editDuringLookup) {
            editDuringLookup = false;
            EXPECT_TRUE(session.addEntity());
            const auto replacement = current->newScene(
                {current->revision(), UnsavedChanges::discard}
            );
            EXPECT_FALSE(replacement);
            if (not replacement) {
                EXPECT_EQ(
                    replacement.error().code(), kc::ErrorCode::invalidArgument
                );
            }
            attemptedReplacement = true;
        }
        return catalog->resolve(guid, expected);
    };
    SceneDocument document(
        *project, scenes, session, SceneSerializer{*assets, lookup}
    );
    current = &document;
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto first = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(first, entry->guid));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    ASSERT_TRUE(
        session.addModel(*session.selectedEntity(), PrimitiveShape::cube)
    );
    ASSERT_TRUE(document.saveAs(
        document.revision(), {"scenes/models.scene", SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(document.newScene({document.revision()}));
    const auto expired = first.read<ModelComponent>();
    ASSERT_FALSE(expired);
    EXPECT_EQ(expired.error().code(), kc::ErrorCode::invalidArgument);
    editDuringLookup = true;
    const auto staleOpen =
        document.openScene("scenes/models.scene", {document.revision()});
    ASSERT_FALSE(staleOpen);
    EXPECT_EQ(staleOpen.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(attemptedReplacement);
    EXPECT_TRUE(document.isDirty());
    EXPECT_EQ(session.entities().size(), 1u);
    ASSERT_TRUE(document.openScene(
        "scenes/models.scene", {document.revision(), UnsavedChanges::discard}
    ));
    ASSERT_EQ(session.entities().size(), 2u);
    EXPECT_EQ(
        session.modelSource(session.entities().front()),
        ModelSource{entry->guid}
    );
    EXPECT_EQ(
        session.modelSource(session.entities().back()),
        ModelSource{PrimitiveShape::cube}
    );
    EXPECT_FALSE(document.isDirty());

    const auto invalid = SceneSerializer{*assets, lookup}.load(
        kc::Path::join(
            project->rootDirectory().toStdString(), "scenes/models.scene"
        )
    );
    ASSERT_TRUE(invalid);
    const auto models = (*invalid)->entitiesWith<ModelComponent>();
    ASSERT_EQ(models.size(), 2u);
    ASSERT_TRUE(models.front().remove<Transform>());
    ASSERT_TRUE((SceneSerializer::save(
        **invalid,
        kc::Path::join(
            project->rootDirectory().toStdString(), "scenes/bad.scene"
        )
    )));
    const auto before = document.revision();
    const auto rejected = document.openScene("scenes/bad.scene", {before});
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(document.revision(), before);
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
    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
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
    const auto matrix = entity.get<Transform>().entityToWorld();
    renderer.failNextPrimitive();
    const auto failedUpload = session.setModel(entity, valid->guid);
    ASSERT_FALSE(failedUpload);
    EXPECT_EQ(failedUpload.error().code(), ErrorCode::deviceOperationFailed);
    EXPECT_EQ(session.modelSource(entity), ModelSource{PrimitiveShape::cube});
    EXPECT_EQ(entity.get<Transform>().entityToWorld(), matrix);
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

TEST_F(SceneModels, RejectsPanoramaGuidForFreshAndCachedModels) {
    const auto modelFile = projectFile("ship.glb");
    ASSERT_TRUE(test::ModelFixture::write(modelFile));
    ASSERT_TRUE(kc::FileSystem{}.touch(projectFile("sky.hdr")));
    catalog->refresh();
    const auto model = catalog->findByPath("ship.glb");
    const auto panorama = catalog->findByPath("sky.hdr");
    ASSERT_TRUE(model && panorama);
    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
    ASSERT_TRUE(session.addEntity());
    const auto entity = *session.selectedEntity();
    EXPECT_FALSE(session.addModel(entity, panorama->guid));
    ASSERT_TRUE(session.addModel(entity, model->guid));

    const kc::FileSystem files;
    const auto metadata = files.readFile(modelFile + ".meta");
    ASSERT_TRUE(metadata);
    auto json = kc::Json::parse(*metadata);
    json["importer"] = "hdr";
    ASSERT_TRUE(files.remove(modelFile));
    ASSERT_TRUE(files.remove(modelFile + ".meta"));
    ASSERT_TRUE(files.writeFile(projectFile("sky.hdr.meta"), json.dump()));
    catalog->refresh();
    ASSERT_TRUE(catalog->findByGuid(model->guid));
    EXPECT_EQ(catalog->findByGuid(model->guid)->kind, AssetKind::panorama);

    ASSERT_TRUE(session.addEntity());
    const auto target = *session.selectedEntity();
    const auto revision = session.revision();
    EXPECT_FALSE(session.addModel(target, model->guid));
    EXPECT_EQ(session.revision(), revision);
    EXPECT_FALSE(target.read<ModelComponent>());
    EXPECT_TRUE(entity.read<ModelComponent>());
}

TEST_F(SceneModels, ValidatesTheProposedModelTogetherWithItsTransform) {
    const auto modelFile = projectFile("scaled/model.gltf");
    ASSERT_TRUE(test::ModelFixture::write(modelFile));
    const kc::FileSystem fs;
    const auto bytes = fs.readFile(modelFile);
    ASSERT_TRUE(bytes);
    auto model = kc::Json::parse(*bytes);
    model["nodes"][1]["scale"] = {3, 1, 1};
    ASSERT_TRUE(fs.writeFile(modelFile, model.dump()));
    catalog->refresh();
    const auto scaled = catalog->findByPath("scaled/model.gltf");
    ASSERT_TRUE(scaled);

    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto entity = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(entity, PrimitiveShape::cube));
    const TransformValues transform{
        .scale = {std::numeric_limits<f32>::max() / 2, 1, 1}
    };
    ASSERT_TRUE(session.setTransform(entity, transform));
    const auto originalModel = entity.get<ModelComponent>().model;
    const auto revision = session.revision();

    const auto rejected = session.setModel(entity, scaled->guid);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(entity.get<ModelComponent>().model, originalModel);
    EXPECT_EQ(session.transformValues(entity), transform);
    EXPECT_EQ(session.revision(), revision);
    EXPECT_EQ(session.scene().resources().descriptions().size(), 1u);

    ASSERT_TRUE(session.setTransform(entity, {}));
    ASSERT_TRUE(session.setModel(entity, scaled->guid));
    EXPECT_EQ(session.modelSource(entity), ModelSource{scaled->guid});
}

TEST_F(SceneModels, DiscardsCandidateWhenSelectionChangesDuringLookup) {
    ASSERT_TRUE(test::ModelFixture::write(projectFile("ship.glb")));
    catalog->refresh();
    const auto entry = catalog->findByPath("ship.glb");
    ASSERT_TRUE(entry);
    SceneSession* active = nullptr;
    SceneDocument* document = nullptr;
    Opt<EntityView> redirected;
    auto parameters = assetLoadContext();
    const auto resolve = parameters.lookup;
    parameters.lookup = [&](const AssetGuid& guid,
                            AssetKind expected) -> Result<kc::Path> {
        const auto selected = active->selectedEntity();
        if (not selected) {
            ADD_FAILURE() << "Expected selection during model lookup";
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Missing selection during model lookup"
            );
        }
        const auto preview = active->beginTransformPreview(*selected);
        EXPECT_FALSE(preview);
        if (not preview) {
            EXPECT_EQ(preview.error().code(), kc::ErrorCode::invalidArgument);
        }

        const auto replacement =
            document->newScene({document->revision(), UnsavedChanges::discard});
        EXPECT_FALSE(replacement);
        if (not replacement) {
            EXPECT_EQ(
                replacement.error().code(), kc::ErrorCode::invalidArgument
            );
        }
        const auto closing =
            document->canClose({document->revision(), UnsavedChanges::discard});
        EXPECT_FALSE(closing);
        if (not closing) {
            EXPECT_EQ(closing.error().code(), kc::ErrorCode::invalidArgument);
        }
        if (auto changed = active->selectEntity(redirected); not changed) {
            return Error::unexpected(changed.error());
        }
        return resolve(guid, expected);
    };
    SceneSession session{defaultNearPlane, {}, std::move(parameters)};
    active = &session;
    auto project = Project::create(directory.path(), "Model preview");
    ASSERT_TRUE(project);
    ProjectScenes scenes{project->rootDirectory().toStdString()};
    SceneDocument sceneDocument(
        *project, scenes, session, SceneSerializer{*assets, resolve}
    );
    document = &sceneDocument;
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
    SceneSession session{defaultNearPlane, {}, assetLoadContext()};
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
    SceneSession session{defaultNearPlane};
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
        Vec3f(entity.get<Transform>().entityToWorld()[3]), (Vec3f{1, 2, 3})
    );
}

TEST(SceneSession, RejectsForeignAndExpiredSelections) {
    SceneSession session{defaultNearPlane};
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
