#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QScopeGuard>

#include "SceneDialogFixture.hh"
#include "SceneWindowFixture.hh"

namespace sl::editor {
namespace {

using Dialogs = test::SceneDialogSequence;
using SceneFileActionsTest = test::SceneWindowFixture;

TEST_F(SceneFileActionsTest, ShowsScenePickersWithNativeDialogsEnabled) {
    const auto previous =
        QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
    const auto restore = qScopeGuard([previous] {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
    });
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->createFolder("scenes/Levels"));
    const auto revision = document->revision();

    const auto cancelPicker = [&](QDialog& dialog) {
        auto* picker = qobject_cast<QFileDialog*>(&dialog);
        EXPECT_NE(picker, nullptr);
        if (picker) {
            EXPECT_TRUE(picker->isVisible());
            EXPECT_TRUE(picker->testOption(QFileDialog::DontUseNativeDialog));
            EXPECT_EQ(picker->directory().absolutePath(), dialogPath("scenes"));
        }
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(&dialog, &escape);
        EXPECT_FALSE(dialog.isVisible());
        if (dialog.isVisible()) {
            dialog.reject();
        }
    };

    for (const auto* name : {"openScene", "saveScene", "saveSceneAs"}) {
        auto* command = action(name);
        ASSERT_NE(command, nullptr);
        Dialogs dialogs{cancelPicker};
        command->trigger();
    }
    auto* actions = window->findChild<SceneFileActions*>();
    ASSERT_NE(actions, nullptr);
    {
        Dialogs dialogs{cancelPicker};
        actions->moveEntry("scenes/Levels");
    }
    EXPECT_EQ(document->revision(), revision);
    EXPECT_TRUE(document->isDirty());
    EXPECT_TRUE(fs.isDirectory(path("scenes/Levels")));
}

TEST_F(
    SceneFileActionsTest, SavesCurrentSceneAndCommitsFocusedInputUsingShortcut
) {
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto target = session.selectedEntity();
    ASSERT_TRUE(target);
    auto* field = window->findChild<QLineEdit*>("positionX");
    ASSERT_NE(field, nullptr);
    field->setFocus(Qt::TabFocusReason);
    field->setText("12.5");
    field->setModified(true);
    QApplication::processEvents();

    auto* save = action("saveScene");
    ASSERT_NE(save, nullptr);
    ASSERT_FALSE(save->shortcut().isEmpty());
    const auto shortcut = save->shortcut()[0];
    {
        Dialogs dialogs{Dialogs::file(dialogPath("scenes/one.scene"))};
        QKeyEvent key(
            QEvent::KeyPress, shortcut.key(), shortcut.keyboardModifiers()
        );
        QApplication::sendEvent(field, &key);
    }
    const auto values = session.transformValues(*target);
    ASSERT_TRUE(values);
    EXPECT_EQ(values->position.x, 12.5f);
    EXPECT_EQ(document->activeScene(), "scenes/one.scene");
    EXPECT_FALSE(document->isDirty());
    EXPECT_TRUE(fs.isFile(path("scenes/one.scene")));
    ASSERT_TRUE(session.setTransform(*target, {.position = {2, 0, 0}}));
    save->trigger();
    const auto loaded = SceneSerializer{}.load(path("scenes/one.scene"));
    ASSERT_TRUE(loaded);
    const auto entities = (*loaded)->entitiesWith<Transform>();
    ASSERT_EQ(entities.size(), 1u);
    const auto& authored = entities.front().get<Transform>().authoredValues();
    ASSERT_TRUE(authored);
    EXPECT_EQ(authored->position.x, 2);
    EXPECT_FALSE(document->isDirty());
}

TEST_F(SceneFileActionsTest, HandlesNewOpenSaveAsAndDirtyDecisions) {
    auto* newSceneAction = action("newScene");
    ASSERT_NE(newSceneAction, nullptr);
    auto* openSceneAction = action("openScene");
    ASSERT_NE(openSceneAction, nullptr);
    auto* saveSceneAsAction = action("saveSceneAs");
    ASSERT_NE(saveSceneAsAction, nullptr);

    ASSERT_TRUE(session.addEntity());
    {
        Dialogs dialogs{Dialogs::answer(QMessageBox::Cancel)};
        newSceneAction->trigger();
    }
    EXPECT_EQ(session.entities().size(), 1u);
    {
        Dialogs dialogs{Dialogs::answer(QMessageBox::Save), Dialogs::cancel()};
        newSceneAction->trigger();
    }
    EXPECT_EQ(session.entities().size(), 1u);
    EXPECT_TRUE(document->isDirty());
    {
        Dialogs dialogs{
            Dialogs::answer(QMessageBox::Save),
            Dialogs::file(dialogPath("scenes/one.scene"))
        };
        newSceneAction->trigger();
    }
    EXPECT_TRUE(session.entities().empty());
    EXPECT_FALSE(document->activeScene());
    EXPECT_TRUE(fs.isFile(path("scenes/one.scene")));
    {
        Dialogs dialogs{Dialogs::file(dialogPath("scenes/one.scene"))};
        openSceneAction->trigger();
    }
    ASSERT_EQ(session.entities().size(), 1u);
    ASSERT_TRUE(session.addEntity());
    {
        Dialogs dialogs{Dialogs::file(dialogPath("scenes/copy.scene"))};
        saveSceneAsAction->trigger();
    }
    EXPECT_EQ(document->activeScene(), "scenes/copy.scene");
    EXPECT_TRUE(fs.isFile(path("scenes/one.scene")));
    EXPECT_FALSE(document->isDirty());

    ASSERT_TRUE(session.addEntity());
    {
        Dialogs dialogs{
            Dialogs::file(dialogPath("scenes/one.scene")),
            Dialogs::answer(QMessageBox::Discard)
        };
        openSceneAction->trigger();
    }
    EXPECT_EQ(session.entities().size(), 1u);
    EXPECT_EQ(document->activeScene(), "scenes/one.scene");
}

TEST_F(SceneFileActionsTest, CancelsOverwriteAndReportsInvalidDestinations) {
    auto* saveSceneAsAction = action("saveSceneAs");
    ASSERT_NE(saveSceneAsAction, nullptr);
    auto* openSceneAction = action("openScene");
    ASSERT_NE(openSceneAction, nullptr);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(fs.writeFile(path("scenes/keep.scene"), "keep"));
    {
        Dialogs dialogs{
            Dialogs::file(dialogPath("scenes/keep.scene")),
            Dialogs::answer(QMessageBox::No)
        };
        saveSceneAsAction->trigger();
    }
    EXPECT_EQ(fs.readFile(path("scenes/keep.scene")), "keep");
    EXPECT_FALSE(document->activeScene());
    EXPECT_TRUE(document->isDirty());
    {
        Dialogs dialogs{
            Dialogs::file(dialogPath("assets/out.scene")),
            Dialogs::answer(QMessageBox::Ok)
        };
        saveSceneAsAction->trigger();
    }
    EXPECT_FALSE(fs.exists(path("assets/out.scene")));
    EXPECT_TRUE(document->isDirty());
    {
        Dialogs dialogs{
            Dialogs::file(dialogPath("scenes/keep.scene")),
            Dialogs::answer(QMessageBox::Yes)
        };
        saveSceneAsAction->trigger();
    }
    EXPECT_EQ(document->activeScene(), "scenes/keep.scene");
    EXPECT_FALSE(document->isDirty());
    ASSERT_TRUE(fs.writeFile(path("scenes/bad.scene"), "not a scene"));
    {
        Dialogs dialogs{
            Dialogs::file(dialogPath("scenes/bad.scene")),
            Dialogs::answer(QMessageBox::Ok)
        };
        openSceneAction->trigger();
    }
    EXPECT_EQ(document->activeScene(), "scenes/keep.scene");
    EXPECT_EQ(session.entities().size(), 1u);
}

TEST_F(SceneFileActionsTest, ProtectsChangesDuringModalDecisionsAndQuit) {
    auto* newSceneAction = action("newScene");
    ASSERT_NE(newSceneAction, nullptr);
    auto* quitEditorAction = action("quitEditor");
    ASSERT_NE(quitEditorAction, nullptr);

    ASSERT_TRUE(session.addEntity());
    {
        Dialogs dialogs{
            [&](QDialog& dialog) {
                EXPECT_TRUE(session.addEntity());
                Dialogs::answer(QMessageBox::Discard)(dialog);
            },
            Dialogs::answer(QMessageBox::Ok)
        };
        newSceneAction->trigger();
    }
    EXPECT_EQ(session.entities().size(), 2u);
    {
        Dialogs dialogs{Dialogs::answer(QMessageBox::Cancel)};
        EXPECT_FALSE(window->close());
    }
    EXPECT_TRUE(window->isVisible());
    {
        Dialogs dialogs{Dialogs::answer(QMessageBox::Cancel)};
        quitEditorAction->trigger();
    }
    EXPECT_TRUE(window->isVisible());
    {
        Dialogs dialogs{Dialogs::answer(QMessageBox::Cancel)};
        QEvent quit(QEvent::Quit);
        QApplication::sendEvent(qApp, &quit);
    }
    EXPECT_TRUE(window->isVisible());
    {
        Dialogs dialogs{Dialogs::answer(QMessageBox::Discard)};
        EXPECT_TRUE(window->close());
    }
    EXPECT_FALSE(window->isVisible());
}

TEST_F(
    SceneFileActionsTest,
    CancelsLegacyTransformGestureWithoutRecomposingTheMatrix
) {
    Scene legacy;
    const auto entity = legacy.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Name>("Legacy"));
    const auto matrix =
        TransformValues{.rotationDegrees = {23, 17, -19}, .scale = {2, -3, 4}}
            .matrix();
    ASSERT_TRUE(matrix);
    ASSERT_TRUE(entity->add<Transform>(*matrix));
    ASSERT_TRUE(SceneSerializer::save(legacy, path("scenes/legacy.scene")));
    ASSERT_TRUE(
        document->openScene("scenes/legacy.scene", {document->revision()})
    );
    ASSERT_EQ(session.entities().size(), 1u);
    const auto target = session.entities().front();
    const auto original = target.get<Transform>();
    ASSERT_TRUE(session.selectEntity(target));
    auto* field = window->findChild<QLineEdit*>("positionX");
    ASSERT_NE(field, nullptr);
    const auto move = [&](QEvent::Type type, int offset) {
        const QPointF point(4 + offset, 4);
        QMouseEvent event(
            type, point, field->mapToGlobal(point),
            type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
            Qt::NoModifier
        );
        QApplication::sendEvent(field, &event);
    };
    move(QEvent::MouseButtonPress, 0);
    move(QEvent::MouseMove, 120);
    EXPECT_TRUE(target.get<Transform>().authoredValues());
    QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(field, &cancel);
    move(QEvent::MouseButtonRelease, 120);
    EXPECT_EQ(target.get<Transform>(), original);
    EXPECT_FALSE(target.get<Transform>().authoredValues());
}

TEST_F(SceneFileActionsTest, FailedSaveStopsDestructiveTransition) {
    auto* newSceneAction = action("newScene");
    ASSERT_NE(newSceneAction, nullptr);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(document->saveAs(
        document->revision(), {"scenes/one.scene", SceneWriteMode::createNew}
    ));
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(fs.remove(path("scenes/one.scene")));
    ASSERT_TRUE(
        fs.createSymlink("../assets/out.scene", path("scenes/one.scene"))
    );
    {
        Dialogs dialogs{
            Dialogs::answer(QMessageBox::Save), Dialogs::answer(QMessageBox::Ok)
        };
        newSceneAction->trigger();
    }
    EXPECT_EQ(document->activeScene(), "scenes/one.scene");
    EXPECT_TRUE(document->isDirty());
    EXPECT_EQ(session.entities().size(), 1u);
    EXPECT_FALSE(fs.exists(path("assets/out.scene")));
}

TEST_F(SceneFileActionsTest, PreservesEditsMadeDuringSettingsWarningOnClose) {
    auto* saveSceneAction = action("saveScene");
    ASSERT_NE(saveSceneAction, nullptr);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(fs.remove(path("project.starlight")));
    {
        Dialogs dialogs{
            Dialogs::file(dialogPath("scenes/one.scene")),
            Dialogs::answer(QMessageBox::Ok)
        };
        saveSceneAction->trigger();
    }
    EXPECT_FALSE(document->isDirty());
    auto* actions = window->findChild<SceneFileActions*>();
    ASSERT_NE(actions, nullptr);
    {
        Dialogs dialogs{
            [&](QDialog& dialog) {
                EXPECT_FALSE(actions->confirmClose());
                window->close();
                EXPECT_TRUE(window->isVisible());
                EXPECT_TRUE(session.addEntity());
                Dialogs::answer(QMessageBox::Ok)(dialog);
            },
            Dialogs::answer(QMessageBox::Ok)
        };
        EXPECT_FALSE(window->close());
    }
    EXPECT_TRUE(window->isVisible());
    EXPECT_TRUE(document->isDirty());
}

}  // namespace
}  // namespace sl::editor
