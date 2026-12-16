#include "launcher/RecentProjects.hh"

#include <gtest/gtest.h>

#include <QDir>
#include <QSettings>
#include <QTemporaryDir>

#include "project/Project.hh"

namespace sl::editor {
namespace {

TEST(RecentProjects, PersistsInOpenOrderAndDeduplicatesByProjectDirectory) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto firstParent = directory.filePath(QStringLiteral("First"));
    const auto secondParent = directory.filePath(QStringLiteral("Second"));
    ASSERT_TRUE(QDir{}.mkdir(firstParent));
    ASSERT_TRUE(QDir{}.mkdir(secondParent));
    const auto first = Project::create(firstParent, QStringLiteral("Demo"));
    const auto second = Project::create(secondParent, QStringLiteral("Demo"));
    ASSERT_TRUE(first) << first.error().message();
    ASSERT_TRUE(second) << second.error().message();

    const auto settingsFile = directory.filePath(QStringLiteral("editor.ini"));
    {
        QSettings settings{settingsFile, QSettings::IniFormat};
        RecentProjects recents{settings};
        EXPECT_TRUE(recents.entries().empty());
        recents.recordOpened(*first);
        recents.recordOpened(*second);
    }

    QSettings settings{settingsFile, QSettings::IniFormat};
    RecentProjects recents{settings};
    const auto entries = recents.entries();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].rootDirectory, second->rootDirectory());
    EXPECT_EQ(entries[1].rootDirectory, first->rootDirectory());
    EXPECT_EQ(entries[0].name, entries[1].name);

    const auto reopened =
        Project::open(first->rootDirectory() + QStringLiteral("/."));
    ASSERT_TRUE(reopened) << reopened.error().message();
    recents.recordOpened(*reopened);
    const auto reordered = recents.entries();
    ASSERT_EQ(reordered.size(), 2u);
    EXPECT_EQ(reordered[0].rootDirectory, first->rootDirectory());
    EXPECT_EQ(reordered[1].rootDirectory, second->rootDirectory());
}

}  // namespace
}  // namespace sl::editor
