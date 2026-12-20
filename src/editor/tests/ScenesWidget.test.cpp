#include "panels/ScenesWidget.hh"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include "SceneDialogFixture.hh"
#include "SceneWindowFixture.hh"
#include "WorkspaceIcon.hh"

namespace sl::editor {
namespace {

using Dialogs = test::SceneDialogSequence;
using ScenesWidgetTest = test::SceneWindowFixture;

QTreeWidgetItem* rowFor(QTreeWidget& tree, const QString& path) {
    for (QTreeWidgetItemIterator row(&tree); *row; ++row) {
        if ((*row)->toolTip(0) == path) {
            return *row;
        }
    }
    return nullptr;
}

void doubleClick(QTreeWidget& tree, QTreeWidgetItem& item) {
    tree.scrollToItem(&item);
    const auto point = tree.visualItemRect(&item).center();
    const auto global = tree.viewport()->mapToGlobal(point);
    for (const auto type :
         {QEvent::MouseButtonPress, QEvent::MouseButtonRelease,
          QEvent::MouseButtonDblClick}) {
        QMouseEvent event(
            type, QPointF(point), QPointF(global), Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
            Qt::NoModifier
        );
        QApplication::sendEvent(tree.viewport(), &event);
    }
}

void pressEnter(QTreeWidget& tree) {
    tree.setFocus();
    QApplication::processEvents();
    QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(&tree, &key);
}

void capture(QWidget& widget, const QString& name) {
    QApplication::processEvents();
    auto image = widget.grab();
    EXPECT_FALSE(image.isNull());
    const auto directory = qEnvironmentVariable("SL_EDITOR_TEST_CAPTURE_DIR");
    if (not directory.isEmpty()) {
        EXPECT_TRUE(image.save(directory + "/" + name + ".png"));
    }
}

TEST_F(
    ScenesWidgetTest,
    OpensByMouseAndKeyboardAndShowsActiveFileIndependentlyOfSelection
) {
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->saveAs(
        document->revision(), {"scenes/one.scene", SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(document->newScene({document->revision()}));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->saveAs(
        document->revision(), {"scenes/two.scene", SceneWriteMode::createNew}
    ));
    auto* tree = window->findChild<QTreeWidget*>("sceneTree");
    ASSERT_NE(tree, nullptr);
    auto* one = rowFor(*tree, "scenes/one.scene");
    auto* two = rowFor(*tree, "scenes/two.scene");
    ASSERT_NE(one, nullptr);
    ASSERT_NE(two, nullptr);
    EXPECT_EQ(two->text(1), "Active");
    tree->setCurrentItem(one);
    EXPECT_EQ(two->text(1), "Active");
    doubleClick(*tree, *one);
    EXPECT_EQ(document->activeScene(), "scenes/one.scene");
    EXPECT_EQ(session.entities().size(), 1u);
    two = rowFor(*tree, "scenes/two.scene");
    ASSERT_NE(two, nullptr);
    tree->setCurrentItem(two);
    pressEnter(*tree);
    EXPECT_EQ(document->activeScene(), "scenes/two.scene");
    EXPECT_EQ(session.entities().size(), 2u);
    const auto* active = rowFor(*tree, "scenes/two.scene");
    ASSERT_NE(active, nullptr);
    EXPECT_EQ(active->text(1), "Active");
}

TEST_F(
    ScenesWidgetTest, CreatesRenamesAndMovesFilesAndUpdatesActiveAssociation
) {
    auto* deleteSceneEntryAction = action("deleteSceneEntry");
    ASSERT_NE(deleteSceneEntryAction, nullptr);
    auto* renameSceneEntryAction = action("renameSceneEntry");
    ASSERT_NE(renameSceneEntryAction, nullptr);
    auto* moveSceneEntryAction = action("moveSceneEntry");
    ASSERT_NE(moveSceneEntryAction, nullptr);

    auto* tree = window->findChild<QTreeWidget*>("sceneTree");
    ASSERT_NE(tree, nullptr);
    auto* create = window->findChild<QPushButton*>("createSceneFolder");
    ASSERT_NE(create, nullptr);
    EXPECT_FALSE(deleteSceneEntryAction->isEnabled());
    {
        Dialogs dialogs{Dialogs::name("Levels")};
        create->click();
    }
    ASSERT_NE(rowFor(*tree, "scenes/Levels"), nullptr);
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->saveAs(
        document->revision(),
        {"scenes/Levels/Start.scene", SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto selection = session.selectedEntity();
    ASSERT_TRUE(selection);
    auto* start = rowFor(*tree, "scenes/Levels/Start.scene");
    ASSERT_NE(start, nullptr);
    tree->setCurrentItem(start);
    {
        Dialogs dialogs{Dialogs::name("start.scene")};
        renameSceneEntryAction->trigger();
    }
    EXPECT_EQ(document->activeScene(), "scenes/Levels/start.scene");
    EXPECT_TRUE(document->isDirty());
    EXPECT_EQ(session.selectedEntity(), selection);
    auto* root = tree->topLevelItem(0);
    ASSERT_NE(root, nullptr);
    tree->setCurrentItem(root);
    {
        Dialogs dialogs{Dialogs::name("Other")};
        create->click();
    }
    auto* levels = rowFor(*tree, "scenes/Levels");
    ASSERT_NE(levels, nullptr);
    tree->setCurrentItem(levels);
    {
        Dialogs dialogs{Dialogs::file(dialogPath("scenes/Other"))};
        moveSceneEntryAction->trigger();
    }
    EXPECT_EQ(document->activeScene(), "scenes/Other/Levels/start.scene");
    EXPECT_EQ(session.selectedEntity(), selection);
    const auto* active = rowFor(*tree, "scenes/Other/Levels/start.scene");
    ASSERT_NE(active, nullptr);
    EXPECT_EQ(active->text(1), "Active");
    ASSERT_TRUE(document->save(document->revision()));
    EXPECT_TRUE(fs.isFile(path("scenes/Other/Levels/start.scene")));
    EXPECT_FALSE(document->isDirty());
}

TEST_F(ScenesWidgetTest, RejectsRecursiveDeletionAfterFileConfirmation) {
    auto* deleteSceneEntryAction = action("deleteSceneEntry");
    ASSERT_NE(deleteSceneEntryAction, nullptr);

    const Str target = "scenes/target.scene";
    const Str note = target + "/note.txt";
    ASSERT_TRUE(fs.writeFile(path(target), "scene"));
    ASSERT_TRUE(document->refreshScenes());
    auto* tree = window->findChild<QTreeWidget*>("sceneTree");
    ASSERT_NE(tree, nullptr);
    auto* row = rowFor(*tree, QString::fromStdString(target));
    ASSERT_NE(row, nullptr);
    tree->setCurrentItem(row);
    {
        Dialogs dialogs{
            [&](QDialog& dialog) {
                auto* message = qobject_cast<QMessageBox*>(&dialog);
                EXPECT_NE(message, nullptr);
                if (message) {
                    EXPECT_FALSE(message->text().contains("all its contents"));
                }
                EXPECT_TRUE(fs.remove(path(target)));
                EXPECT_TRUE(fs.createDirectoryNew(path(target)));
                EXPECT_TRUE(fs.writeFile(path(note), "keep"));
                Dialogs::answer(QMessageBox::Yes)(dialog);
            },
            Dialogs::answer(QMessageBox::Ok)
        };
        deleteSceneEntryAction->trigger();
    }
    EXPECT_EQ(fs.readFile(path(note)), "keep");
    EXPECT_EQ(scenes->folders(), (std::vector<Str>{"scenes", target}));
}

TEST_F(ScenesWidgetTest, ProtectsDirtyActiveSceneDuringRecursiveDeletion) {
    auto* deleteSceneEntryAction = action("deleteSceneEntry");
    ASSERT_NE(deleteSceneEntryAction, nullptr);

    ASSERT_TRUE(document->createFolder("scenes/Levels"));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->saveAs(
        document->revision(),
        {"scenes/Levels/one.scene", SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(fs.writeFile(path("scenes/Levels/notes.txt"), "keep"));
    auto* tree = window->findChild<QTreeWidget*>("sceneTree");
    ASSERT_NE(tree, nullptr);
    auto* levels = rowFor(*tree, "scenes/Levels");
    ASSERT_NE(levels, nullptr);
    tree->setCurrentItem(levels);
    {
        Dialogs dialogs{[](QDialog& dialog) {
            auto* confirmation = qobject_cast<QMessageBox*>(&dialog);
            EXPECT_NE(confirmation, nullptr);
            if (confirmation) {
                EXPECT_TRUE(confirmation->text().contains("non-scene files"));
                capture(dialog, "delete-confirmation");
            }
            Dialogs::answer(QMessageBox::Cancel)(dialog);
        }};
        deleteSceneEntryAction->trigger();
    }
    EXPECT_TRUE(fs.isFile(path("scenes/Levels/notes.txt")));
    {
        Dialogs dialogs{
            Dialogs::answer(QMessageBox::Yes), Dialogs::saveCopy(),
            Dialogs::cancel()
        };
        deleteSceneEntryAction->trigger();
    }
    EXPECT_TRUE(document->isDirty());
    EXPECT_TRUE(fs.isFile(path("scenes/Levels/one.scene")));
    {
        Dialogs dialogs{
            Dialogs::answer(QMessageBox::Yes), Dialogs::saveCopy(),
            Dialogs::file(dialogPath("scenes/Levels/rescue.scene")),
            Dialogs::answer(QMessageBox::Ok)
        };
        deleteSceneEntryAction->trigger();
    }
    EXPECT_TRUE(fs.isFile(path("scenes/Levels/one.scene")));
    {
        Dialogs dialogs{
            Dialogs::answer(QMessageBox::Yes), Dialogs::saveCopy(),
            Dialogs::file(dialogPath("scenes/rescue.scene"))
        };
        deleteSceneEntryAction->trigger();
    }
    EXPECT_FALSE(fs.exists(path("scenes/Levels")));
    EXPECT_FALSE(document->isDirty());
    EXPECT_FALSE(document->activeScene());
    EXPECT_TRUE(session.entities().empty());
    EXPECT_NE(rowFor(*tree, "scenes/rescue.scene"), nullptr);

    ASSERT_TRUE(
        document->openScene("scenes/rescue.scene", {document->revision()})
    );
    ASSERT_TRUE(session.addEntity());
    auto* rescue = rowFor(*tree, "scenes/rescue.scene");
    ASSERT_NE(rescue, nullptr);
    tree->setCurrentItem(rescue);
    {
        Dialogs dialogs{
            Dialogs::answer(QMessageBox::Yes),
            Dialogs::answer(QMessageBox::Discard)
        };
        deleteSceneEntryAction->trigger();
    }
    EXPECT_FALSE(fs.exists(path("scenes/rescue.scene")));
    EXPECT_FALSE(document->activeScene());
    EXPECT_FALSE(document->isDirty());
}

TEST_F(ScenesWidgetTest, RestoresDockVisibilityAndAddsPanelToOlderLayout) {
    auto* docks = window->findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    auto* scenesDock = docks->findDockWidget("scenes");
    auto* assetsDock = docks->findDockWidget("assets");
    ASSERT_NE(scenesDock, nullptr);
    ASSERT_NE(assetsDock, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 6);
    EXPECT_EQ(scenesDock->dockAreaWidget(), assetsDock->dockAreaWidget());
    scenesDock->toggleView(false);
    EXPECT_TRUE(window->close());
    window.reset();
    showWindow();
    docks = window->findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    scenesDock = docks->findDockWidget("scenes");
    ASSERT_NE(scenesDock, nullptr);
    EXPECT_TRUE(scenesDock->isClosed());
    scenesDock->toggleView(true);
    EXPECT_FALSE(scenesDock->isClosed());

    Workspace older{session, *assets, {}};
    older.show();
    older.addViewport();
    settings->setValue("workspace/layout", older.saveLayout());
    window.reset();
    showWindow();
    docks = window->findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    scenesDock = docks->findDockWidget("scenes");
    ASSERT_NE(scenesDock, nullptr);
    EXPECT_NE(docks->findDockWidget("viewport-2"), nullptr);
    scenesDock->toggleView(true);
    EXPECT_FALSE(scenesDock->isClosed());
    auto* reset = window->findChild<QPushButton*>("resetWorkspace");
    ASSERT_NE(reset, nullptr);
    reset->click();
    docks = window->findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    scenesDock = docks->findDockWidget("scenes");
    assetsDock = docks->findDockWidget("assets");
    ASSERT_NE(scenesDock, nullptr);
    ASSERT_NE(assetsDock, nullptr);
    EXPECT_EQ(scenesDock->dockAreaWidget(), assetsDock->dockAreaWidget());
}

TEST_F(
    ScenesWidgetTest, RendersLongNamesAndEmptySelectedFocusedAndErrorStates
) {
    auto* actions = window->findChild<SceneFileActions*>();
    ASSERT_NE(actions, nullptr);
    const auto color = window->palette().color(QPalette::Text);
    ScenesWidget panel(
        *scenes, *document, *actions, WorkspaceIcon::folder(color),
        WorkspaceIcon::scene(color)
    );
    panel.resize(620, 240);
    panel.show();
    capture(panel, "scenes-empty");

    const Str folder =
        "scenes/A long folder containing the first chapter and its scenes";
    const Str file = folder +
                     "/A long scene name containing many words to exercise "
                     "elision and readability.scene";
    ASSERT_TRUE(document->createFolder(folder));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->saveAs(
        document->revision(), {file, SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(session.addEntity());
    auto* tree = panel.findChild<QTreeWidget*>("sceneTree");
    ASSERT_NE(tree, nullptr);
    auto* row = rowFor(*tree, QString::fromStdString(file));
    ASSERT_NE(row, nullptr);
    tree->setCurrentItem(row);
    tree->setFocus();
    capture(panel, "scenes-normal");
    panel.resize(280, 180);
    capture(panel, "scenes-narrow");
    EXPECT_EQ(row->toolTip(0), QString::fromStdString(file));

    capture(*window, "workspace-normal");
    window->resize(760, 550);
    capture(*window, "workspace-long-title");
    auto* title = window->findChild<QLabel*>("sceneTitle");
    ASSERT_NE(title, nullptr);
    EXPECT_TRUE(title->text().endsWith("*"));
    EXPECT_TRUE(title->toolTip().contains(QString::fromStdString(file)));

    ASSERT_TRUE(fs.removeAll(path("scenes")));
    scenes->refresh();
    capture(panel, "scenes-error");
    auto* errors = panel.findChild<QPlainTextEdit*>("sceneErrors");
    ASSERT_NE(errors, nullptr);
    EXPECT_FALSE(errors->toPlainText().isEmpty());
    const auto* create = panel.findChild<QPushButton*>("createSceneFolder");
    ASSERT_NE(create, nullptr);
    EXPECT_FALSE(create->isEnabled());
}

}  // namespace
}  // namespace sl::editor
