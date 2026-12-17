#include "Workspace.hh"

#include <DockManager.h>
#include <gtest/gtest.h>

#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <algorithm>

#include "EditorTheme.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"

namespace sl::editor {
namespace {

TEST(WorkspaceLayout, OpensPanelsAroundOneViewport) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 5);
    auto* outliner = docks->findDockWidget(QStringLiteral("outliner"));
    auto* inspector = docks->findDockWidget(QStringLiteral("inspector"));
    auto* console = docks->findDockWidget(QStringLiteral("console"));
    auto* view = docks->findDockWidget(QStringLiteral("viewport-1"));
    ASSERT_NE(outliner, nullptr);
    ASSERT_NE(inspector, nullptr);
    ASSERT_NE(console, nullptr);
    auto* browser = docks->findDockWidget(QStringLiteral("assets"));
    ASSERT_NE(browser, nullptr);
    EXPECT_EQ(browser->dockAreaWidget(), console->dockAreaWidget());
    QMenu panels;
    workspace.addPanelActions(panels);
    EXPECT_TRUE(panels.actions().contains(browser->toggleViewAction()));
    ASSERT_NE(view, nullptr);

    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).x(),
        outliner->mapTo(&workspace, QPoint{}).x()
    );
    EXPECT_LT(
        outliner->mapTo(&workspace, QPoint{}).y(),
        inspector->mapTo(&workspace, QPoint{}).y()
    );
    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).x(),
        inspector->mapTo(&workspace, QPoint{}).x()
    );
    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).y(),
        browser->mapTo(&workspace, QPoint{}).y()
    );
    EXPECT_GT(view->width(), outliner->width());
    EXPECT_GT(view->width(), inspector->width());
    EXPECT_GT(view->height(), browser->height());
}

TEST(WorkspaceLayout, RestoresLayoutSavedWithoutAssetsPanel) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace previous{session, assets, {}};
    previous.resize(1200, 760);
    previous.show();
    previous.addViewport();
    QApplication::processEvents();
    auto* docks = previous.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    auto* browser = docks->findDockWidget("assets");
    ASSERT_NE(browser, nullptr);
    docks->removeDockWidget(browser);
    browser->deleteLater();
    Workspace restored{session, assets, previous.saveLayout()};
    restored.resize(900, 600);
    restored.show();
    QApplication::processEvents();
    auto* manager = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(manager, nullptr);
    EXPECT_NE(manager->findDockWidget("viewport-2"), nullptr);
    auto* panel = manager->findDockWidget("assets");
    ASSERT_NE(panel, nullptr);
    panel->toggleView(true);
    QApplication::processEvents();
    EXPECT_TRUE(panel->isVisible());
}

TEST(WorkspaceLayout, RestoresSplitAndFloatingViewports) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();
    workspace.addViewport();
    workspace.addViewport();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    auto* third = docks->findDockWidget(QStringLiteral("viewport-3"));
    ASSERT_NE(third, nullptr);
    third->setFloating();
    QApplication::processEvents();
    ASSERT_TRUE(third->isInFloatingContainer());

    Workspace restored{session, assets, workspace.saveLayout()};
    restored.resize(1200, 760);
    restored.show();
    QApplication::processEvents();

    auto* restoredDocks = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(restoredDocks, nullptr);
    auto* first = restoredDocks->findDockWidget(QStringLiteral("viewport-1"));
    auto* second = restoredDocks->findDockWidget(QStringLiteral("viewport-2"));
    auto* floating =
        restoredDocks->findDockWidget(QStringLiteral("viewport-3"));
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    ASSERT_NE(floating, nullptr);
    EXPECT_TRUE(floating->isInFloatingContainer());
    EXPECT_NE(first->dockAreaWidget(), second->dockAreaWidget());
    EXPECT_LT(
        first->mapTo(&restored, QPoint{}).x(),
        second->mapTo(&restored, QPoint{}).x()
    );

    second->closeDockWidget();
    EXPECT_EQ(
        restoredDocks->findDockWidget(QStringLiteral("viewport-2")), nullptr
    );
    restored.resetLayout();
    auto* resetDocks = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(resetDocks, nullptr);
    EXPECT_EQ(resetDocks->dockWidgetsMap().size(), 5);
    EXPECT_TRUE(resetDocks->floatingWidgets().isEmpty());
}

TEST(WorkspaceLayout, ResetsWhenSavedDockStateIsInvalid) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{
        session,
        assets,
        {
            {QStringLiteral("dockState"), QByteArray{"invalid state"}},
            {QStringLiteral("viewports"),
             QStringList{QStringLiteral("viewport-2")}},
        }
    };
    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 5);
    EXPECT_EQ(docks->findDockWidget(QStringLiteral("viewport-2")), nullptr);
}

TEST(WorkspaceAuthoring, EditsTheSelectedEntityAcrossLayoutReset) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    auto* create =
        workspace.findChild<QPushButton*>(QStringLiteral("addEntity"));
    ASSERT_NE(create, nullptr);
    create->click();
    const auto first = session.selectedEntity();
    ASSERT_TRUE(first);
    create->click();
    ASSERT_EQ(session.entities().size(), 2);
    ASSERT_NE(session.selectedEntity(), first);

    auto* outliner =
        workspace.findChild<QTreeView*>(QStringLiteral("sceneEntities"));
    ASSERT_NE(outliner, nullptr);
    outliner->selectionModel()->select(
        outliner->model()->index(0, 0), QItemSelectionModel::ClearAndSelect
    );
    EXPECT_EQ(session.selectedEntity(), first);
    auto* add =
        workspace.findChild<QToolButton*>(QStringLiteral("addComponent"));
    ASSERT_NE(add, nullptr);
    const auto actions = add->menu()->actions();
    const auto pointAction =
        std::ranges::find_if(actions, [](const QAction* action) {
            return action->text() == QStringLiteral("Point Light");
        });
    ASSERT_NE(pointAction, actions.end());
    auto* point = *pointAction;
    ASSERT_TRUE(point->isEnabled());
    point->trigger();
    EXPECT_FALSE(point->isEnabled());
    EXPECT_TRUE(first->read<PointLightComponent>());
    EXPECT_FALSE(session.entities().back().read<PointLightComponent>());

    workspace.resetLayout();
    EXPECT_EQ(session.selectedEntity(), first);
    auto* components =
        workspace.findChild<QTreeWidget*>(QStringLiteral("sceneComponents"));
    ASSERT_NE(components, nullptr);
    ASSERT_EQ(components->topLevelItemCount(), 2);
    EXPECT_EQ(
        components->topLevelItem(1)->text(0), QStringLiteral("Point Light")
    );
    outliner = workspace.findChild<QTreeView*>(QStringLiteral("sceneEntities"));
    ASSERT_NE(outliner, nullptr);
    outliner->selectionModel()->clearSelection();
    EXPECT_FALSE(session.selectedEntity());
    add = workspace.findChild<QToolButton*>(QStringLiteral("addComponent"));
    ASSERT_NE(add, nullptr);
    EXPECT_FALSE(add->isEnabled());
}

}  // namespace
}  // namespace sl::editor

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    sl::editor::applyEditorTheme(app);
    return RUN_ALL_TESTS();
}
