#include <gtest/gtest.h>

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTreeView>
#include <QTreeWidget>
#include <kcore/io/FileSystem.hh>
#include <utility>

#include "EditorSession.hh"
#include "launcher/LauncherDialog.hh"
#include "launcher/RecentProjects.hh"

namespace sl::editor {
namespace {

Opt<Project> selectRecentProject(RecentProjects& recents) {
    LauncherDialog launcher{recents};
    launcher.show();
    auto* list =
        launcher.findChild<QListWidget*>(QStringLiteral("recentProjects"));
    if (not list || list->count() == 0) {
        return {};
    }
    list->setCurrentRow(0);
    list->setFocus();
    QApplication::processEvents();
    QKeyEvent activate{QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier};
    QApplication::sendEvent(list, &activate);
    return launcher.takeSelectedProject();
}

QWidget* findProjectWindow(const QString& name) {
    for (auto* window : QApplication::topLevelWidgets()) {
        if (window->isVisible() && window->windowTitle().startsWith(name)) {
            return window;
        }
    }
    return nullptr;
}

TEST(EditorStartup, OpeningARecentProjectStartsAFreshSceneSession) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto name = QStringLiteral("First Light");
    const auto created = Project::create(directory.path(), name);
    ASSERT_TRUE(created) << created.error().message();
    QSettings settings{
        directory.filePath(QStringLiteral("editor.ini")), QSettings::IniFormat
    };
    RecentProjects recents{settings};
    recents.recordOpened(*created);

    const auto model = kc::Path::join(
        created->rootDirectory().toStdString(), "assets/robot.glb"
    );
    ASSERT_TRUE(kc::FileSystem{}.writeFile(model, "source"));

    int initialRows = 0;
    {
        auto project = selectRecentProject(recents);
        ASSERT_TRUE(project);
        EditorSession editor{std::move(*project), settings};
        auto* window = findProjectWindow(name);
        ASSERT_NE(window, nullptr);
        auto* browser = window->findChild<QTreeWidget*>("assetTree");
        ASSERT_NE(browser, nullptr);
        ASSERT_EQ(browser->topLevelItem(0)->childCount(), 1);
        EXPECT_EQ(browser->topLevelItem(0)->child(0)->text(0), "robot.glb");
        auto* title = window->findChild<QLabel*>(QStringLiteral("sceneTitle"));
        auto* outliner =
            window->findChild<QTreeView*>(QStringLiteral("sceneEntities"));
        auto* add =
            window->findChild<QPushButton*>(QStringLiteral("addEntity"));
        ASSERT_NE(title, nullptr);
        ASSERT_NE(outliner, nullptr);
        ASSERT_NE(add, nullptr);
        const auto cocoa =
            QApplication::platformName() == QStringLiteral("cocoa");
        EXPECT_EQ(
            title->text(), cocoa ? QStringLiteral("Sunset Trail")
                                 : QStringLiteral("Untitled Scene")
        );
        initialRows = outliner->model()->rowCount();
        if (cocoa) {
            EXPECT_GT(initialRows, 0);
        }
        add->click();
        EXPECT_EQ(outliner->model()->rowCount(), initialRows + 1);
        EXPECT_TRUE(window->close());
    }

    auto project = selectRecentProject(recents);
    ASSERT_TRUE(project);
    EditorSession editor{std::move(*project), settings};
    auto* window = findProjectWindow(name);
    ASSERT_NE(window, nullptr);
    auto* outliner =
        window->findChild<QTreeView*>(QStringLiteral("sceneEntities"));
    ASSERT_NE(outliner, nullptr);
    EXPECT_EQ(outliner->model()->rowCount(), initialRows);
    EXPECT_TRUE(window->close());
}

}  // namespace
}  // namespace sl::editor
