#include "project/Project.hh"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <kcore/io/FileSystem.hh>

namespace sl::editor {
namespace {

TEST(Project, CreatesWorkspaceAndOpensItAfterMoving) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    auto created =
        Project::create(directory.path(), QStringLiteral("  Demo 世界  "));
    ASSERT_TRUE(created) << created.error().message();
    EXPECT_EQ(created->name(), QStringLiteral("Demo 世界"));
    const QDir root{created->rootDirectory()};
    EXPECT_TRUE(QFileInfo{root.filePath(QStringLiteral("assets"))}.isDir());
    EXPECT_TRUE(QFileInfo{root.filePath(QStringLiteral("scenes"))}.isDir());
    EXPECT_TRUE(QFileInfo{root.filePath(QStringLiteral("resources"))}.isDir());

    const auto opened = Project::open(root.path());
    ASSERT_TRUE(opened) << opened.error().message();
    EXPECT_EQ(opened->rootDirectory(), created->rootDirectory());
    EXPECT_EQ(opened->name(), created->name());

    ASSERT_TRUE(created->setActiveScene(Str{"scenes/start.scene"}));
    const auto movedPath = directory.filePath(QStringLiteral("Moved"));
    ASSERT_TRUE(QDir{}.rename(root.path(), movedPath));
    const auto moved = Project::open(movedPath);
    ASSERT_TRUE(moved) << moved.error().message();
    EXPECT_EQ(moved->rootDirectory(), QDir{movedPath}.canonicalPath());
    EXPECT_EQ(moved->name(), created->name());
    EXPECT_EQ(moved->settings().activeScene, "scenes/start.scene");
}

TEST(Project, PersistsAndClearsActiveSceneWithoutLosingOtherSettings) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    auto project = Project::create(directory.path(), "Demo");
    ASSERT_TRUE(project);
    EXPECT_FALSE(project->settings().activeScene);
    const kc::Path root{project->rootDirectory().toStdString()};
    const kc::Path path = kc::Path::join(root, "project.starlight");
    const kc::FileSystem fs;
    ASSERT_TRUE(fs.writeFile(
        path,
        R"({"version":1,"name":"Demo","other":42,"settings":{"other":"value"}})"
    ));

    ASSERT_TRUE(project->setActiveScene(Str{"scenes/maps/start.scene"}));
    const auto opened = Project::open(project->rootDirectory());
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened->settings().activeScene, "scenes/maps/start.scene");
    ASSERT_TRUE(project->setActiveScene({}));
    EXPECT_FALSE(project->settings().activeScene);
    const auto bytes = fs.readFile(path);
    ASSERT_TRUE(bytes);
    const auto json =
        QJsonDocument::fromJson(QByteArray::fromStdString(*bytes)).object();
    EXPECT_EQ(json.value("other").toInt(), 42);
    EXPECT_EQ(
        json.value("settings").toObject().value("other").toString(), "value"
    );
    const auto cleared = Project::open(project->rootDirectory());
    ASSERT_TRUE(cleared);
    EXPECT_FALSE(cleared->settings().activeScene);
}

TEST(Project, ReportsMalformedSettingsAndRepairsOnlyOnSuccessfulUpdate) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    auto created = Project::create(directory.path(), "Demo");
    ASSERT_TRUE(created);
    const kc::Path path = kc::Path::join(
        created->rootDirectory().toStdString(), "project.starlight"
    );
    const kc::FileSystem fs;
    ASSERT_TRUE(fs.writeFile(
        path,
        R"({"version":1,"name":"Demo","settings":{"activeScene":42,"other":true}})"
    ));
    auto project = Project::open(created->rootDirectory());
    ASSERT_TRUE(project);
    ASSERT_TRUE(project->settingsReadError());
    EXPECT_EQ(
        project->settingsReadError()->code(), kc::ErrorCode::invalidConfig
    );
    EXPECT_FALSE(project->settings().activeScene);
    ASSERT_TRUE(project->setActiveScene(Str{"scenes/demo.scene"}));
    EXPECT_FALSE(project->settingsReadError());
    ASSERT_TRUE(fs.remove(path));
    const auto missingMetadata = project->setActiveScene({});
    ASSERT_FALSE(missingMetadata);
    EXPECT_EQ(missingMetadata.error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(project->settings().activeScene, "scenes/demo.scene");
    ASSERT_TRUE(
        fs.writeFile(path, R"({"version":1,"name":"Demo","settings":[]})")
    );
    const auto malformed = Project::open(created->rootDirectory());
    ASSERT_TRUE(malformed);
    ASSERT_TRUE(malformed->settingsReadError());
    EXPECT_EQ(
        malformed->settingsReadError()->code(), kc::ErrorCode::invalidConfig
    );
}

TEST(Project, PreservesAnOccupiedDestinationAndRejectsAnIncompleteWorkspace) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto name = QStringLiteral("Occupied");
    const QDir parent{directory.path()};
    ASSERT_TRUE(parent.mkdir(name));
    const QDir root{directory.filePath(name)};
    ASSERT_TRUE(root.mkdir(QStringLiteral("assets")));
    QFile existing{root.filePath(QStringLiteral("assets/keep.txt"))};
    ASSERT_TRUE(existing.open(QIODevice::WriteOnly));
    const QByteArray contents{"keep this"};
    ASSERT_EQ(existing.write(contents), contents.size());
    existing.close();

    const auto result = Project::create(parent.path(), name);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), kc::ErrorCode::fileSystemError);
    EXPECT_FALSE(root.exists(QStringLiteral("project.starlight")));
    ASSERT_TRUE(existing.open(QIODevice::ReadOnly));
    EXPECT_EQ(existing.readAll(), contents);
    const auto opened = Project::open(root.path());
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().code(), kc::ErrorCode::fileNotFound);
}

TEST(Project, RejectsInvalidAndUnsupportedMetadata) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QFile file{directory.filePath(QStringLiteral("project.starlight"))};
    const auto writeProject = [&](const QByteArray& contents) {
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        ASSERT_EQ(file.write(contents), contents.size());
        file.close();
    };

    writeProject("{");
    const auto malformed = Project::open(directory.path());
    ASSERT_FALSE(malformed);
    EXPECT_EQ(malformed.error().code(), kc::ErrorCode::invalidConfig);

    writeProject(R"({"version": 2})");
    const auto unsupported = Project::open(directory.path());
    ASSERT_FALSE(unsupported);
    EXPECT_EQ(unsupported.error().code(), kc::ErrorCode::invalidConfig);
    EXPECT_NE(unsupported.error().message().find("unsupported"), Str::npos);
}

TEST(Project, RejectsNamesThatCanEscapeTheParentFolder) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto result =
        Project::create(directory.path(), QStringLiteral("../Outside"));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_TRUE(QDir{directory.path()}.isEmpty());
}

}  // namespace
}  // namespace sl::editor
