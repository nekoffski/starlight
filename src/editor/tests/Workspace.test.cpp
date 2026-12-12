#include "Workspace.hh"

#include <DockManager.h>
#include <gtest/gtest.h>

#include <QApplication>

namespace sl::editor {
namespace {

TEST(WorkspaceLayout, OpensPanelsAroundOneViewport) {
    Workspace workspace{{}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 4);
    auto* outliner = docks->findDockWidget(QStringLiteral("outliner"));
    auto* inspector = docks->findDockWidget(QStringLiteral("inspector"));
    auto* console = docks->findDockWidget(QStringLiteral("console"));
    auto* view = docks->findDockWidget(QStringLiteral("viewport-1"));
    ASSERT_NE(outliner, nullptr);
    ASSERT_NE(inspector, nullptr);
    ASSERT_NE(console, nullptr);
    ASSERT_NE(view, nullptr);

    EXPECT_LT(
        outliner->mapTo(&workspace, QPoint{}).x(),
        view->mapTo(&workspace, QPoint{}).x()
    );
    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).x(),
        inspector->mapTo(&workspace, QPoint{}).x()
    );
    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).y(),
        console->mapTo(&workspace, QPoint{}).y()
    );
    EXPECT_GT(view->width(), outliner->width());
    EXPECT_GT(view->width(), inspector->width());
    EXPECT_GT(view->height(), console->height());
}

TEST(WorkspaceLayout, RestoresSplitAndFloatingViewports) {
    Workspace workspace{{}};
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

    Workspace restored{workspace.saveLayout()};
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
    EXPECT_EQ(resetDocks->dockWidgetsMap().size(), 4);
    EXPECT_TRUE(resetDocks->floatingWidgets().isEmpty());
}

TEST(WorkspaceLayout, ResetsWhenSavedDockStateIsInvalid) {
    Workspace workspace{{
        {QStringLiteral("dockState"), QByteArray{"invalid state"}},
        {QStringLiteral("viewports"),
         QStringList{QStringLiteral("viewport-2")}},
    }};
    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 4);
    EXPECT_EQ(docks->findDockWidget(QStringLiteral("viewport-2")), nullptr);
}

}  // namespace
}  // namespace sl::editor

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    QApplication app(argc, argv);
    return RUN_ALL_TESTS();
}
