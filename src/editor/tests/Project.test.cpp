#include "project/Project.hh"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace sl::editor {
namespace {

TEST(Project, CreatesWorkspaceAndOpensItAfterMoving) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto created =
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

    const auto movedPath = directory.filePath(QStringLiteral("Moved"));
    ASSERT_TRUE(QDir{}.rename(root.path(), movedPath));
    const auto moved = Project::open(movedPath);
    ASSERT_TRUE(moved) << moved.error().message();
    EXPECT_EQ(moved->rootDirectory(), QDir{movedPath}.canonicalPath());
    EXPECT_EQ(moved->name(), created->name());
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
