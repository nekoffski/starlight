#include "scene/SceneDocument.hh"

#include <gtest/gtest.h>

#include <QScopeGuard>
#include <QTemporaryDir>
#include <kcore/io/FileSystem.hh>
#include <memory>
#include <utility>

#include "project/Project.hh"
#include "project/ProjectScenes.hh"

namespace sl::editor {
namespace {

constexpr f32 pointShadowNearPlane = 0.25f;

class SceneDocumentTest : public testing::Test {
   protected:
    QTemporaryDir directory;
    kc::FileSystem fs;
    Opt<Project> project;
    SceneSession session{pointShadowNearPlane};
    std::unique_ptr<ProjectScenes> scenes;
    std::unique_ptr<SceneDocument> document;

    void SetUp() override {
        ASSERT_TRUE(directory.isValid());
        auto created = Project::create(directory.path(), "Demo");
        ASSERT_TRUE(created);
        project = std::move(*created);
        scenes = std::make_unique<ProjectScenes>(
            project->rootDirectory().toStdString()
        );
        document = std::make_unique<SceneDocument>(
            *project, *scenes, session, SceneSerializer{}
        );
        scenes->refresh();
    }

    kc::Path path(const Str& relative) const {
        return kc::Path::join(project->rootDirectory().toStdString(), relative);
    }

    Result<void> saveAs(const Str& relative) {
        return document->saveAs(
            document->revision(), {relative, SceneWriteMode::createNew}
        );
    }
};

TEST_F(SceneDocumentTest, SavesOnlyCommittedTransforms) {
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(saveAs("scenes/base.scene"));
    const auto baseline = document->revision();
    const auto selected = session.selectedEntity();
    ASSERT_TRUE(selected);
    const auto target = *selected;
    const TransformValues moved{.position = {2, 3, 4}};
    {
        auto preview = session.beginTransformPreview(target);
        ASSERT_TRUE(preview);
        ASSERT_TRUE(preview->update(moved));

        const auto blockedSave = saveAs("scenes/temp.scene");
        ASSERT_FALSE(blockedSave);
        EXPECT_EQ(blockedSave.error().code(), kc::ErrorCode::invalidArgument);

        const auto blockedTransition =
            document->newScene({baseline, UnsavedChanges::discard});
        ASSERT_FALSE(blockedTransition);
        EXPECT_EQ(
            blockedTransition.error().code(), kc::ErrorCode::invalidArgument
        );
        EXPECT_EQ(session.selectedEntity(), selected);
        EXPECT_EQ(session.transformValues(target), moved);
        EXPECT_EQ(document->revision(), baseline);
    }
    EXPECT_FALSE(document->isDirty());

    auto preview = session.beginTransformPreview(target);
    ASSERT_TRUE(preview);
    ASSERT_TRUE(preview->update(moved));
    preview->commit();
    EXPECT_TRUE(document->isDirty());

    {
        auto other = session.beginTransformPreview(target);
        ASSERT_TRUE(other);
        ASSERT_TRUE(other->update({}));
    }
    EXPECT_TRUE(document->isDirty());

    ASSERT_TRUE(saveAs("scenes/final.scene"));
    const auto saved = SceneSerializer{}.load(path("scenes/final.scene"));
    ASSERT_TRUE(saved);
    const auto entities = (*saved)->entitiesWith<Transform>();
    ASSERT_EQ(entities.size(), 1u);
    EXPECT_EQ(entities.front().get<Transform>().authoredValues(), moved);
}

TEST_F(
    SceneDocumentTest, PublishesLoadedSceneAssociationAndCleanBaselineTogether
) {
    ASSERT_TRUE(session.addEntity());
    const auto selection = session.selectedEntity();
    ASSERT_TRUE(selection);
    const auto target = *selection;
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    const TransformValues transform{
        .rotationDegrees = {450, 13, 30}, .scale = {-2, 1, 3}
    };
    ASSERT_TRUE(session.setTransform(target, transform));
    const auto lightValues = session.directionalLightValues(target);
    ASSERT_TRUE(lightValues);
    auto sun = *lightValues;
    ASSERT_TRUE(sun.setAnglesDegrees(73, 90));
    ASSERT_TRUE(session.setDirectionalLight(target, sun));
    EXPECT_TRUE(document->isDirty());
    ASSERT_TRUE(saveAs("scenes/one.scene"));
    EXPECT_FALSE(document->isDirty());
    ASSERT_TRUE(session.addEntity());
    const auto dirtyTransition = document->newScene({document->revision()});
    ASSERT_FALSE(dirtyTransition);
    EXPECT_EQ(dirtyTransition.error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_TRUE(
        document->newScene({document->revision(), UnsavedChanges::discard})
    );
    EXPECT_TRUE(session.entities().empty());
    const auto expired = target.read<Name>();
    ASSERT_FALSE(expired);
    EXPECT_EQ(expired.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(document->activeScene());
    EXPECT_FALSE(document->isDirty());

    int publications = 0;
    QObject::connect(&session, &SceneSession::entitiesChanged, [&] {
        if (publications++ != 0) {
            return;
        }
        EXPECT_EQ(document->activeScene(), "scenes/one.scene");
        EXPECT_FALSE(document->isDirty());
        EXPECT_FALSE(session.selectedEntity());
        const auto edit = session.addEntity();
        ASSERT_FALSE(edit);
        EXPECT_EQ(edit.error().code(), kc::ErrorCode::invalidArgument);
        const auto transition = document->newScene({document->revision()});
        ASSERT_FALSE(transition);
        EXPECT_EQ(transition.error().code(), kc::ErrorCode::invalidArgument);
    });
    int catalogPublications = 0;
    QObject::connect(scenes.get(), &ProjectScenes::catalogChanged, [&] {
        if (catalogPublications++ == 0) {
            EXPECT_EQ(document->activeScene(), "scenes/one.scene");
            EXPECT_FALSE(document->isDirty());
            const auto edit = session.addEntity();
            ASSERT_FALSE(edit);
            EXPECT_EQ(edit.error().code(), kc::ErrorCode::invalidArgument);
        }
    });
    ASSERT_TRUE(
        document->openScene("scenes/one.scene", {document->revision()})
    );
    ASSERT_EQ(session.entities().size(), 1u);
    const auto loaded = session.entities().front();
    EXPECT_EQ(session.transformValues(loaded), transform);
    EXPECT_EQ(session.directionalLightValues(loaded), sun);
    EXPECT_TRUE(loaded.read<PointLightComponent>());
    EXPECT_EQ(project->settings().activeScene, "scenes/one.scene");
    ASSERT_TRUE(session.selectEntity(loaded));
    auto edited = transform;
    edited.position.x = 7;
    ASSERT_TRUE(session.setTransform(loaded, edited));
    auto point = loaded.get<PointLightComponent>();
    point.intensity = 5;
    ASSERT_TRUE(session.setPointLight(loaded, point));
    sun.intensity = 2;
    ASSERT_TRUE(session.setDirectionalLight(loaded, sun));
    ASSERT_TRUE(document->save(document->revision()));
    ASSERT_TRUE(
        document->openScene("scenes/one.scene", {document->revision()})
    );
    ASSERT_EQ(session.entities().size(), 1u);
    const auto reopened = session.entities().front();
    EXPECT_EQ(session.transformValues(reopened), edited);
    EXPECT_EQ(reopened.get<PointLightComponent>(), point);
    EXPECT_EQ(session.directionalLightValues(reopened), sun);
    ASSERT_TRUE(session.addEntity());
    const auto nextSelection = session.selectedEntity();
    ASSERT_TRUE(nextSelection);
    EXPECT_EQ(nextSelection->get<Name>().get(), "Entity 2");
}

TEST_F(
    SceneDocumentTest, ProtectsAuthoringFromFailedLoadsSavesAndStaleTransitions
) {
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(saveAs("scenes/one.scene"));
    const auto selection = session.selectedEntity();
    const auto stale = document->revision();
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(fs.writeFile(path("scenes/bad.scene"), "bad JSON"));
    const auto malformed = document->openScene(
        "scenes/bad.scene", {document->revision(), UnsavedChanges::discard}
    );
    ASSERT_FALSE(malformed);
    EXPECT_EQ(malformed.error().code(), kc::ErrorCode::jsonParsingError);
    const auto staleOpen = document->openScene(
        "scenes/one.scene", {stale, UnsavedChanges::discard}
    );
    ASSERT_FALSE(staleOpen);
    EXPECT_EQ(staleOpen.error().code(), kc::ErrorCode::invalidArgument);
    const auto staleNew = document->newScene({stale, UnsavedChanges::discard});
    ASSERT_FALSE(staleNew);
    EXPECT_EQ(staleNew.error().code(), kc::ErrorCode::invalidArgument);
    const auto staleClose =
        document->canClose({stale, UnsavedChanges::discard});
    ASSERT_FALSE(staleClose);
    EXPECT_EQ(staleClose.error().code(), kc::ErrorCode::invalidArgument);
    const auto collision = saveAs("scenes/bad.scene");
    ASSERT_FALSE(collision);
    EXPECT_EQ(collision.error().code(), kc::ErrorCode::fileSystemError);
    const auto outside = saveAs("assets/outside.scene");
    ASSERT_FALSE(outside);
    EXPECT_EQ(outside.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(fs.readFile(path("scenes/bad.scene")), "bad JSON");
    EXPECT_EQ(session.selectedEntity(), selection);
    EXPECT_EQ(document->activeScene(), "scenes/one.scene");
    EXPECT_TRUE(document->isDirty());

    ASSERT_TRUE(saveAs("scenes/copy.scene"));
    EXPECT_EQ(document->activeScene(), "scenes/copy.scene");
    EXPECT_FALSE(document->isDirty());
    EXPECT_TRUE(fs.isFile(path("scenes/one.scene")));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->save(document->revision()));
    const auto loaded = SceneSerializer{}.load(path("scenes/copy.scene"));
    ASSERT_TRUE(loaded);
    EXPECT_EQ((*loaded)->entitiesWith<>().size(), 2u);
}

TEST_F(SceneDocumentTest, RejectsIncompatibleEditorScenesWithoutPublishing) {
    Scene invalid;
    const auto entity = invalid.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Name>("Invalid point"));
    ASSERT_TRUE(entity->add<PointLightComponent>());
    ASSERT_TRUE(SceneSerializer::save(invalid, path("scenes/invalid.scene")));
    ASSERT_TRUE(session.addEntity());
    const auto before = document->revision();
    const auto target = session.selectedEntity();
    const auto rejected = document->openScene(
        "scenes/invalid.scene", {before, UnsavedChanges::discard}
    );
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(rejected.error().message().contains("Invalid point"));
    EXPECT_TRUE(rejected.error().message().contains("Transform"));
    EXPECT_EQ(document->revision(), before);
    EXPECT_EQ(session.selectedEntity(), target);
    auto matrix = Mat4f{1};
    matrix[1].x = 0.3f;
    ASSERT_TRUE(entity->add<Transform>(matrix));
    ASSERT_TRUE(SceneSerializer::save(invalid, path("scenes/invalid.scene")));
    const auto rejectedShear = document->openScene(
        "scenes/invalid.scene", {before, UnsavedChanges::discard}
    );
    ASSERT_FALSE(rejectedShear);
    EXPECT_EQ(rejectedShear.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(document->revision(), before);

    ASSERT_TRUE(entity->set(Transform{}));
    auto light = entity->get<PointLightComponent>();
    light.range = pointShadowNearPlane / 2;
    ASSERT_TRUE(entity->set(light));
    ASSERT_TRUE(SceneSerializer::save(invalid, path("scenes/invalid.scene")));
    const auto rejectedShadow = document->openScene(
        "scenes/invalid.scene", {before, UnsavedChanges::discard}
    );
    ASSERT_FALSE(rejectedShadow);
    EXPECT_EQ(rejectedShadow.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(rejectedShadow.error().message().contains("near plane"));
    EXPECT_EQ(document->revision(), before);
    EXPECT_EQ(session.selectedEntity(), target);

    light.range = pointShadowNearPlane * 2;
    ASSERT_TRUE(entity->set(light));
    ASSERT_TRUE(SceneSerializer::save(invalid, path("scenes/invalid.scene")));
    ASSERT_TRUE(document->openScene(
        "scenes/invalid.scene", {before, UnsavedChanges::discard}
    ));
    ASSERT_EQ(session.entities().size(), 1u);
    EXPECT_EQ(session.entities().front().get<PointLightComponent>(), light);
}

TEST_F(
    SceneDocumentTest,
    PreservesLegacyMatrixUntilCommittedEditAndRestoresSnapshot
) {
    Scene legacy;
    const auto entity = legacy.createEntity();
    ASSERT_TRUE(entity);
    const auto authored =
        TransformValues{.rotationDegrees = {23, 17, -19}, .scale = {2, -3, 4}}
            .matrix();
    ASSERT_TRUE(authored);
    ASSERT_TRUE(entity->add<Transform>(*authored));
    ASSERT_TRUE(SceneSerializer::save(legacy, path("scenes/legacy.scene")));
    ASSERT_TRUE(
        document->openScene("scenes/legacy.scene", {document->revision()})
    );
    ASSERT_EQ(session.entities().size(), 1u);
    const auto loaded = session.entities().front();
    const auto original = loaded.get<Transform>();
    EXPECT_FALSE(original.authoredValues());
    ASSERT_TRUE(session.selectEntity(loaded));
    auto derived = session.transformValues(loaded);
    ASSERT_TRUE(derived);
    {
        auto preview = session.beginTransformPreview(loaded);
        ASSERT_TRUE(preview);
        auto moved = *derived;
        moved.position.x += 1;
        ASSERT_TRUE(preview->update(moved));
    }
    EXPECT_EQ(loaded.get<Transform>(), original);
    EXPECT_FALSE(document->isDirty());
    ASSERT_TRUE(session.setTransform(loaded, *derived));
    EXPECT_FALSE(document->isDirty());
    EXPECT_EQ(loaded.get<Transform>(), original);
    ASSERT_TRUE(document->save(document->revision()));
    derived->position.x = 4;
    ASSERT_TRUE(session.setTransform(loaded, *derived));
    EXPECT_TRUE(loaded.get<Transform>().authoredValues());
    ASSERT_TRUE(session.setTransformComponent(loaded, original));
    EXPECT_EQ(loaded.get<Transform>(), original);
}

TEST_F(SceneDocumentTest, KeepsEditsMadeAfterTheSavedRevisionDirty) {
    ASSERT_TRUE(session.addEntity());
    bool edited = false;
    QObject::connect(scenes.get(), &ProjectScenes::catalogChanged, [&] {
        if (not edited) {
            edited = true;
            EXPECT_FALSE(document->isDirty());
            EXPECT_EQ(document->activeScene(), "scenes/one.scene");
            EXPECT_TRUE(session.addEntity());
        }
    });
    ASSERT_TRUE(saveAs("scenes/one.scene"));
    EXPECT_TRUE(document->isDirty());
    const auto saved = SceneSerializer{}.load(path("scenes/one.scene"));
    ASSERT_TRUE(saved);
    EXPECT_EQ((*saved)->entitiesWith<>().size(), 1u);
    EXPECT_EQ(session.entities().size(), 2u);
}

TEST_F(
    SceneDocumentTest, MovesAndDeletesActiveDescendantsWithRevisionBoundRescue
) {
    ASSERT_TRUE(document->createFolder("scenes/Levels"));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(saveAs("scenes/Levels/Start.scene"));
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto selection = session.selectedEntity();
    const auto original = document->revision();
    Opt<Str> expectedActive = "scenes/Moved/Start.scene";
    bool expectedDirty = true;
    QObject::connect(scenes.get(), &ProjectScenes::catalogChanged, [&] {
        EXPECT_EQ(document->activeScene(), expectedActive);
        EXPECT_EQ(document->isDirty(), expectedDirty);
    });
    ASSERT_TRUE(document->moveEntry("scenes/Levels", "scenes/Moved"));
    EXPECT_EQ(document->activeScene(), "scenes/Moved/Start.scene");
    EXPECT_EQ(project->settings().activeScene, document->activeScene());
    EXPECT_TRUE(document->isDirty());
    EXPECT_EQ(session.selectedEntity(), selection);
    EXPECT_EQ(session.revision(), original.sceneRevision);
    ASSERT_TRUE(fs.writeFile(path("scenes/Moved/other.txt"), "other"));
    const auto moved = scenes->entry("scenes/Moved");
    ASSERT_TRUE(moved);
    const auto staleRemoval =
        document->removeEntry(*moved, original, UnsavedChanges::discard);
    ASSERT_FALSE(staleRemoval);
    EXPECT_EQ(staleRemoval.error().code(), kc::ErrorCode::invalidArgument);
    const auto dirtyRemoval = document->removeEntry(
        *moved, document->revision(), UnsavedChanges::requireClean
    );
    ASSERT_FALSE(dirtyRemoval);
    EXPECT_EQ(dirtyRemoval.error().code(), kc::ErrorCode::invalidArgument);
    const auto sameFolder = SceneSaveDestination{
        "scenes/Moved/rescue.scene", SceneWriteMode::createNew
    };
    const auto inside =
        document->removeEntry(*moved, document->revision(), sameFolder);
    ASSERT_FALSE(inside);
    EXPECT_EQ(inside.error().code(), kc::ErrorCode::invalidArgument);
    if (fs.info(path("scenes/moved"))) {
        const auto alias = SceneSaveDestination{
            "scenes/moved/rescue.scene", SceneWriteMode::createNew
        };
        const auto aliased =
            document->removeEntry(*moved, document->revision(), alias);
        ASSERT_FALSE(aliased);
        EXPECT_EQ(aliased.error().code(), kc::ErrorCode::invalidArgument);
    }
    ASSERT_TRUE(fs.writeFile(path("scenes/occupied.scene"), "keep"));
    const auto occupied = document->removeEntry(
        *moved, document->revision(),
        SceneSaveDestination{"scenes/occupied.scene", SceneWriteMode::createNew}
    );
    ASSERT_FALSE(occupied);
    EXPECT_EQ(occupied.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_TRUE(fs.isFile(path("scenes/Moved/Start.scene")));
    EXPECT_TRUE(document->isDirty());
    expectedActive.reset();
    expectedDirty = false;
    ASSERT_TRUE(document->removeEntry(
        *moved, document->revision(),
        SceneSaveDestination{"scenes/rescue.scene", SceneWriteMode::createNew}
    ));
    EXPECT_FALSE(fs.exists(path("scenes/Moved")));
    EXPECT_FALSE(document->activeScene());
    EXPECT_FALSE(document->isDirty());
    EXPECT_TRUE(session.entities().empty());
    EXPECT_FALSE(project->settings().activeScene);
    const auto rescue = SceneSerializer{}.load(path("scenes/rescue.scene"));
    ASSERT_TRUE(rescue);
    EXPECT_EQ((*rescue)->entitiesWith<Transform>().size(), 1u);
}

TEST_F(SceneDocumentTest, KeepsProjectAssociationsAndSceneFilesIndependent) {
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(saveAs("scenes/one.scene"));

    auto other = Project::create(directory.path(), "Other");
    ASSERT_TRUE(other);
    ProjectScenes otherScenes{other->rootDirectory().toStdString()};
    SceneSession otherSession{pointShadowNearPlane};
    SceneDocument otherDocument(
        *other, otherScenes, otherSession, SceneSerializer{}
    );
    ASSERT_TRUE(otherDocument.restoreActiveScene());
    EXPECT_FALSE(otherDocument.activeScene());
    EXPECT_TRUE(otherSession.entities().empty());
    ASSERT_TRUE(otherSession.addEntity());
    ASSERT_TRUE(otherSession.addEntity());
    ASSERT_TRUE(otherDocument.saveAs(
        otherDocument.revision(),
        {"scenes/one.scene", SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(otherDocument.newScene({otherDocument.revision()}));
    EXPECT_FALSE(other->settings().activeScene);
    EXPECT_EQ(project->settings().activeScene, "scenes/one.scene");
    EXPECT_EQ(session.entities().size(), 1u);
    const auto firstFile = SceneSerializer{}.load(path("scenes/one.scene"));
    const auto secondFile = SceneSerializer{}.load(
        kc::Path::join(other->rootDirectory().toStdString(), "scenes/one.scene")
    );
    ASSERT_TRUE(firstFile && secondFile);
    EXPECT_EQ((*firstFile)->entitiesWith<>().size(), 1u);
    EXPECT_EQ((*secondFile)->entitiesWith<>().size(), 2u);
}

TEST_F(SceneDocumentTest, MovesAndRemovesEntriesWithAMissingActiveAncestor) {
    ASSERT_TRUE(document->createFolder("scenes/Levels"));
    ASSERT_TRUE(document->createFolder("scenes/Levels/Active"));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(saveAs("scenes/Levels/Active/one.scene"));
    ASSERT_TRUE(session.addEntity());
    const auto selected = session.selectedEntity();
    ASSERT_TRUE(
        fs.rename(path("scenes/Levels/Active"), path("scenes/ExternallyMoved"))
    );
    ASSERT_TRUE(fs.writeFile(path("scenes/unrelated.scene"), "unrelated"));
    ASSERT_TRUE(
        document->moveEntry("scenes/unrelated.scene", "scenes/renamed.scene")
    );
    EXPECT_EQ(document->activeScene(), "scenes/Levels/Active/one.scene");
    const auto unrelated = scenes->entry("scenes/renamed.scene");
    ASSERT_TRUE(unrelated);
    ASSERT_TRUE(document->removeEntry(
        *unrelated, document->revision(), UnsavedChanges::requireClean
    ));
    ASSERT_TRUE(document->moveEntry("scenes/Levels", "scenes/Renamed"));
    EXPECT_EQ(document->activeScene(), "scenes/Renamed/Active/one.scene");
    EXPECT_EQ(project->settings().activeScene, document->activeScene());
    EXPECT_TRUE(document->isDirty());
    EXPECT_EQ(session.selectedEntity(), selected);
    EXPECT_TRUE(fs.isFile(path("scenes/ExternallyMoved/one.scene")));
    const auto missingParent = document->save(document->revision());
    ASSERT_FALSE(missingParent);
    EXPECT_EQ(missingParent.error().code(), kc::ErrorCode::fileNotFound);
    ASSERT_TRUE(saveAs("scenes/rescue.scene"));
    EXPECT_FALSE(document->isDirty());
}

TEST_F(SceneDocumentTest, ReconcilesActiveSceneAfterFailedRecursiveRemoval) {
    ASSERT_TRUE(document->createFolder("scenes/Target"));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(saveAs("scenes/Target/one.scene"));
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    const auto target = session.selectedEntity();
    ASSERT_TRUE(document->createFolder("scenes/Target/locked"));
    ASSERT_TRUE(fs.writeFile(path("scenes/Target/locked/keep.txt"), "keep"));
    const auto locked = path("scenes/Target/locked");
    ASSERT_TRUE(fs.setPermissions(locked, 0500));
    const auto restorePermissions = qScopeGuard([&] {
        if (fs.isDirectory(locked)) {
            EXPECT_TRUE(fs.setPermissions(locked, 0700));
        }
    });
    if (fs.remove(path("scenes/Target/locked/keep.txt"))) {
        GTEST_SKIP() << "Filesystem permits removal from read-only directories";
    }

    const auto folder = scenes->entry("scenes/Target");
    ASSERT_TRUE(folder);
    const auto result = document->removeEntry(
        *folder, document->revision(), UnsavedChanges::discard
    );
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_TRUE(fs.isFile(path("scenes/Target/locked/keep.txt")));
    const auto survived = scenes->sceneFileExists("scenes/Target/one.scene");
    ASSERT_TRUE(survived);
    if (*survived) {
        EXPECT_EQ(session.selectedEntity(), target);
        EXPECT_TRUE(document->isDirty());
        EXPECT_EQ(document->activeScene(), "scenes/Target/one.scene");
    } else {
        EXPECT_FALSE(session.selectedEntity());
        EXPECT_TRUE(session.entities().empty());
        EXPECT_FALSE(document->isDirty());
        EXPECT_FALSE(document->activeScene());
    }
    EXPECT_EQ(project->settings().activeScene, document->activeScene());
}

TEST_F(
    SceneDocumentTest,
    UsesActualSpellingAndPreservesAssociationWhenInspectionFails
) {
    ASSERT_TRUE(document->createFolder("scenes/Levels"));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(saveAs("scenes/Levels/Start.scene"));
    if (fs.info(path("scenes/levels/start.scene"))) {
        ASSERT_TRUE(document->openScene(
            "scenes/levels/start.scene", {document->revision()}
        ));
        EXPECT_EQ(document->activeScene(), "scenes/Levels/Start.scene");
        ASSERT_TRUE(document->moveEntry("scenes/levels", "scenes/LEVELS"));
        EXPECT_EQ(document->activeScene(), "scenes/LEVELS/Start.scene");
    }
    const auto original = document->activeScene();
    ASSERT_TRUE(original);
    ASSERT_TRUE(session.addEntity());
    const auto activeFolder = kc::Path{*original}.parent().str();
    ASSERT_TRUE(fs.rename(path(activeFolder), path("scenes/moved-away")));
    ASSERT_TRUE(fs.createSymlink("moved-away", path(activeFolder)));
    const auto moved = scenes->entry("scenes/moved-away");
    ASSERT_TRUE(moved);
    const auto rejected = document->removeEntry(
        *moved, document->revision(), UnsavedChanges::discard
    );
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(document->activeScene(), original);
    EXPECT_TRUE(document->isDirty());
    EXPECT_TRUE(fs.isFile(path("scenes/moved-away/Start.scene")));
}

TEST_F(SceneDocumentTest, RestoresPreferenceAndRetriesFailedSettingsWrites) {
    ASSERT_TRUE(session.addEntity());
    const auto metadata = path("project.starlight");
    const auto bytes = fs.readFile(metadata);
    ASSERT_TRUE(bytes);
    ASSERT_TRUE(fs.remove(metadata));
    int warnings = 0;
    QObject::connect(
        document.get(), &SceneDocument::settingsWriteFailed,
        [&](const QString&) { ++warnings; }
    );
    ASSERT_TRUE(saveAs("scenes/one.scene"));
    EXPECT_FALSE(document->isDirty());
    EXPECT_EQ(warnings, 1);
    EXPECT_EQ(document->activeScene(), "scenes/one.scene");
    EXPECT_FALSE(project->settings().activeScene);
    ASSERT_TRUE(fs.writeFile(metadata, *bytes));
    document->syncSettings();
    EXPECT_EQ(project->settings().activeScene, "scenes/one.scene");

    auto reopened = Project::open(project->rootDirectory());
    ASSERT_TRUE(reopened);
    SceneSession fresh{pointShadowNearPlane};
    SceneDocument restored(*reopened, *scenes, fresh, SceneSerializer{});
    ASSERT_TRUE(restored.restoreActiveScene());
    EXPECT_EQ(restored.activeScene(), "scenes/one.scene");
    EXPECT_FALSE(restored.isDirty());
    EXPECT_EQ(fresh.entities().size(), 1u);
    ASSERT_TRUE(fs.remove(path("scenes/one.scene")));
    SceneSession empty{pointShadowNearPlane};
    SceneDocument missing(*reopened, *scenes, empty, SceneSerializer{});
    const auto restoredMissing = missing.restoreActiveScene();
    ASSERT_FALSE(restoredMissing);
    EXPECT_EQ(restoredMissing.error().code(), kc::ErrorCode::fileNotFound);
    missing.syncSettings();
    EXPECT_EQ(reopened->settings().activeScene, "scenes/one.scene");
    EXPECT_FALSE(missing.activeScene());
    EXPECT_FALSE(missing.isDirty());
}

}  // namespace
}  // namespace sl::editor
