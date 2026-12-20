#include "project/ProjectScenes.hh"

#include <gtest/gtest.h>

#include <QTemporaryDir>
#include <memory>

#include "project/Project.hh"

namespace sl::editor {
namespace {

class ProjectSceneFiles : public testing::Test {
   protected:
    QTemporaryDir directory;
    kc::FileSystem fs;
    Opt<Project> project;
    std::unique_ptr<ProjectScenes> scenes;

    kc::Path path(const Str& relative) const {
        return kc::Path::join(project->rootDirectory().toStdString(), relative);
    }

    void SetUp() override {
        ASSERT_TRUE(directory.isValid());
        auto created = Project::create(directory.path(), "Demo");
        ASSERT_TRUE(created);
        project = std::move(*created);
        scenes = std::make_unique<ProjectScenes>(
            project->rootDirectory().toStdString()
        );
    }
};

TEST_F(ProjectSceneFiles, ScansNestedScenesAndPublishesOnlyOnRefresh) {
    ASSERT_TRUE(scenes->createFolder("scenes/levels"));
    ASSERT_TRUE(fs.writeFile(path("scenes/levels/a.SCENE"), "scene"));
    ASSERT_TRUE(fs.writeFile(path("scenes/not-scene.txt"), "keep"));
    ASSERT_TRUE(fs.createSymlink("levels", path("scenes/alias")));
    ASSERT_TRUE(fs.createDirectoryNew(path("scenes/invalid\\name")));
    ASSERT_TRUE(fs.writeFile(path("scenes/invalid\\name.scene"), "scene"));
    int notifications = 0;
    QObject::connect(scenes.get(), &ProjectScenes::catalogChanged, [&] {
        ++notifications;
    });

    scenes->refresh();
    EXPECT_EQ(notifications, 1);
    EXPECT_EQ(scenes->folders(), (std::vector<Str>{"scenes", "scenes/levels"}));
    EXPECT_EQ(scenes->entries(), (std::vector<Str>{"scenes/levels/a.SCENE"}));
    EXPECT_EQ(scenes->issues().size(), 2u);
    ASSERT_TRUE(scenes->createFolder("scenes/new"));
    EXPECT_EQ(notifications, 1);
    EXPECT_EQ(scenes->folders().size(), 2u);
    scenes->refresh();
    EXPECT_EQ(notifications, 2);
    EXPECT_EQ(scenes->folders().size(), 3u);
}

TEST_F(ProjectSceneFiles, RejectsEscapesAndUnsafeEntries) {
    ASSERT_TRUE(fs.writeFile(path("assets/outside.scene"), "keep"));
    ASSERT_TRUE(fs.createSymlink("../assets", path("scenes/alias")));
    ASSERT_TRUE(
        fs.createSymlink("../assets/outside.scene", path("scenes/link.scene"))
    );
    for (const Str invalid :
         {"assets/outside.scene", "scenes/../assets/outside.scene",
          "scenes/alias/outside.scene", "scenes/link.scene", "scenes//a.scene",
          "scenes/./a.scene", "/scenes/a.scene"}) {
        const auto file = scenes->resolveSceneFile(invalid);
        ASSERT_FALSE(file) << invalid;
        EXPECT_EQ(file.error().code(), kc::ErrorCode::invalidArgument);
        const auto destination = scenes->resolveSaveDestination(invalid);
        ASSERT_FALSE(destination) << invalid;
        EXPECT_EQ(destination.error().code(), kc::ErrorCode::invalidArgument);
    }

    const auto missing = scenes->resolveSceneFile("scenes/a.txt");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code(), kc::ErrorCode::fileNotFound);
    const auto nonSceneDestination =
        scenes->resolveSaveDestination("scenes/a.txt");
    ASSERT_FALSE(nonSceneDestination);
    EXPECT_EQ(
        nonSceneDestination.error().code(), kc::ErrorCode::invalidArgument
    );

    const auto outside = scenes->relativePath(path("assets/outside.scene"));
    ASSERT_FALSE(outside);
    EXPECT_EQ(outside.error().code(), kc::ErrorCode::invalidArgument);
    const auto removedRoot = scenes->remove({{"scenes", path("scenes")}, true});
    ASSERT_FALSE(removedRoot);
    EXPECT_EQ(removedRoot.error().code(), kc::ErrorCode::invalidArgument);
    const auto movedRoot = scenes->move("scenes", "scenes/new");
    ASSERT_FALSE(movedRoot);
    EXPECT_EQ(movedRoot.error().code(), kc::ErrorCode::invalidArgument);
    const auto duplicatedRoot = scenes->createFolder("scenes");
    ASSERT_FALSE(duplicatedRoot);
    EXPECT_EQ(duplicatedRoot.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_EQ(fs.readFile(path("assets/outside.scene")), "keep");
}

TEST_F(ProjectSceneFiles, MovesAndRemovesEntriesWithoutReplacingCollisions) {
    ASSERT_TRUE(scenes->createFolder("scenes/levels"));
    ASSERT_TRUE(scenes->createFolder("scenes/other"));
    ASSERT_TRUE(fs.writeFile(path("scenes/levels/one.scene"), "one"));
    ASSERT_TRUE(fs.writeFile(path("scenes/other/one.scene"), "other"));
    const auto collision =
        scenes->move("scenes/levels/one.scene", "scenes/other/one.scene");
    ASSERT_FALSE(collision);
    EXPECT_EQ(collision.error().code(), kc::ErrorCode::invalidArgument);
    const auto nested = scenes->move("scenes/levels", "scenes/levels/nested");
    ASSERT_FALSE(nested);
    EXPECT_EQ(nested.error().code(), kc::ErrorCode::invalidArgument);
    const auto invalidExtension =
        scenes->move("scenes/levels/one.scene", "scenes/levels/one.txt");
    ASSERT_FALSE(invalidExtension);
    EXPECT_EQ(invalidExtension.error().code(), kc::ErrorCode::invalidArgument);
    const auto duplicate = scenes->createFolder("scenes/levels");
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_EQ(fs.readFile(path("scenes/other/one.scene")), "other");

    const auto move = scenes->move("scenes/levels", "scenes/other/levels");
    ASSERT_TRUE(move) << move.error().message();
    EXPECT_EQ(move->source.relative, "scenes/levels");
    EXPECT_EQ(move->destination.relative, "scenes/other/levels");
    EXPECT_EQ(scenes->sceneFileExists("scenes/levels/one.scene"), false);
    EXPECT_EQ(scenes->sceneFileExists("scenes/other/levels/one.scene"), true);
    ASSERT_TRUE(fs.writeFile(path("scenes/other/levels/notes.txt"), "notes"));
    ASSERT_TRUE(fs.writeFile(path("assets/keep.txt"), "keep"));
    ASSERT_TRUE(fs.createSymlink(
        "../../../assets", path("scenes/other/levels/external")
    ));
    const auto levels = scenes->entry("scenes/other/levels");
    ASSERT_TRUE(levels);
    ASSERT_TRUE(scenes->remove(*levels));
    EXPECT_FALSE(fs.exists(path("scenes/other/levels")));
    EXPECT_TRUE(fs.isDirectory(path("assets")));
    EXPECT_EQ(fs.readFile(path("assets/keep.txt")), "keep");
}

TEST_F(ProjectSceneFiles, ResolvesFilesystemAliasesAndCaseRenames) {
    ASSERT_TRUE(scenes->createFolder("scenes/Levels"));
    ASSERT_TRUE(fs.writeFile(path("scenes/Levels/Start.scene"), "one"));
    const auto file = scenes->resolveSceneFile("scenes/Levels/Start.scene");
    ASSERT_TRUE(file);
    const auto dialog = scenes->relativePath(file->absolute);
    ASSERT_TRUE(dialog);
    EXPECT_EQ(*dialog, file->relative);

    const bool insensitive =
        fs.info(path("scenes/levels/start.scene")).has_value();
    if (insensitive) {
        const auto alias =
            scenes->resolveSceneFile("scenes/levels/start.scene");
        ASSERT_TRUE(alias);
        EXPECT_EQ(alias->relative, file->relative);
        const auto projectAlias = kc::Path::join(
            kc::Path{project->rootDirectory().toStdString()}.parent(),
            "demo/scenes/levels/start.scene"
        );
        const auto absoluteAlias = scenes->relativePath(projectAlias);
        ASSERT_TRUE(absoluteAlias);
        EXPECT_EQ(*absoluteAlias, file->relative);
        EXPECT_EQ(
            scenes->contains("scenes/LEVELS", "scenes/levels/new.scene"), true
        );
        const auto destination =
            scenes->resolveSaveDestination("scenes/levels/new.scene");
        ASSERT_TRUE(destination);
        EXPECT_EQ(destination->relative, "scenes/Levels/new.scene");
    } else {
        const auto missing =
            scenes->resolveSceneFile("scenes/levels/start.scene");
        ASSERT_FALSE(missing);
        EXPECT_EQ(missing.error().code(), kc::ErrorCode::fileNotFound);
        ASSERT_TRUE(scenes->createFolder("scenes/levels"));
        EXPECT_EQ(
            scenes->contains("scenes/Levels", "scenes/levels/new.scene"), false
        );
    }
    const auto move =
        scenes->move("scenes/Levels/Start.scene", "scenes/Levels/start.scene");
    ASSERT_TRUE(move) << move.error().message();
    EXPECT_EQ(move->destination.relative, "scenes/Levels/start.scene");
    const auto renamed = scenes->resolveSceneFile("scenes/Levels/start.scene");
    ASSERT_TRUE(renamed);
    EXPECT_EQ(renamed->relative, move->destination.relative);
}

TEST_F(ProjectSceneFiles, DistinguishesMissingPathsFromUnsafeInspection) {
    EXPECT_EQ(scenes->sceneFileExists("scenes/missing/deleted.scene"), false);
    ASSERT_TRUE(scenes->createFolder("scenes/levels"));
    EXPECT_EQ(
        scenes->contains("scenes/levels", "scenes/levels/missing/one.scene"),
        true
    );
    EXPECT_EQ(
        scenes->contains("scenes/levels", "scenes/missing/one.scene"), false
    );
    const auto missingParent =
        scenes->resolveSaveDestination("scenes/levels/missing/one.scene");
    ASSERT_FALSE(missingParent);
    EXPECT_EQ(missingParent.error().code(), kc::ErrorCode::fileNotFound);
    ASSERT_TRUE(fs.writeFile(path("scenes/file"), "bytes"));
    const auto fileParent =
        scenes->sceneFileExists("scenes/file/deleted.scene");
    ASSERT_FALSE(fileParent);
    EXPECT_EQ(fileParent.error().code(), kc::ErrorCode::invalidArgument);
    ASSERT_TRUE(fs.createSymlink("../assets", path("scenes/alias")));
    const auto symlinkParent =
        scenes->sceneFileExists("scenes/alias/deleted.scene");
    ASSERT_FALSE(symlinkParent);
    EXPECT_EQ(symlinkParent.error().code(), kc::ErrorCode::invalidArgument);
}

}  // namespace
}  // namespace sl::editor
