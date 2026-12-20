#pragma once

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QTimer>
#include <deque>
#include <functional>
#include <initializer_list>
#include <utility>

namespace sl::editor::test {

// Answer actual modal Qt dialogs from their nested event loops.
class SceneDialogSequence {
   public:
    using Step = std::function<void(QDialog&)>;

    explicit SceneDialogSequence(std::initializer_list<Step> steps)
        : m_steps(steps) {
        QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] {
            auto* dialog =
                qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (not dialog) {
                return;
            }
            if (m_steps.empty()) {
                ADD_FAILURE() << "Unexpected modal dialog: "
                              << dialog->windowTitle().toStdString();
                dialog->reject();
                return;
            }
            auto step = std::move(m_steps.front());
            m_steps.pop_front();
            step(*dialog);
        });
        m_timer.start(10);
    }

    ~SceneDialogSequence() {
        m_timer.stop();
        EXPECT_TRUE(m_steps.empty()) << "Expected dialog was not shown";
    }

    static Step file(QString path) {
        return [path = std::move(path)](QDialog& dialog) {
            auto* picker = qobject_cast<QFileDialog*>(&dialog);
            if (not picker) {
                ADD_FAILURE() << "Expected a file dialog";
                dialog.reject();
                return;
            }
            EXPECT_TRUE(picker->isVisible());
            if (QApplication::platformName() != "cocoa") {
                picker->selectFile(path);
                QMetaObject::invokeMethod(picker, "accept");
                return;
            }

            // On Cocoa, selectFile can leave the suggested name in the field.
            auto* filename = picker->findChild<QLineEdit*>("fileNameEdit");
            auto* buttons = picker->findChild<QDialogButtonBox*>();
            auto* confirm =
                buttons ? buttons->button(
                              picker->acceptMode() == QFileDialog::AcceptSave
                                  ? QDialogButtonBox::Save
                                  : QDialogButtonBox::Open
                          )
                        : nullptr;
            if (not filename || not confirm) {
                ADD_FAILURE() << "Expected visible file picker controls";
                dialog.reject();
                return;
            }
            filename->setFocus();
            filename->selectAll();
            filename->insert(path);
            if (not confirm->isEnabled()) {
                ADD_FAILURE() << "File picker did not enable the action for "
                              << path.toStdString();
                dialog.reject();
                return;
            }
            confirm->click();
        };
    }

    static Step answer(QMessageBox::StandardButton button) {
        return [button](QDialog& dialog) {
            auto* message = qobject_cast<QMessageBox*>(&dialog);
            if (not message || not message->button(button)) {
                ADD_FAILURE() << "Expected a message box button";
                dialog.reject();
                return;
            }
            message->button(button)->click();
        };
    }

    static Step saveCopy() {
        return [](QDialog& dialog) {
            auto* message = qobject_cast<QMessageBox*>(&dialog);
            if (message) {
                for (auto* button : message->buttons()) {
                    if (message->buttonRole(button) ==
                        QMessageBox::AcceptRole) {
                        button->click();
                        return;
                    }
                }
            }
            ADD_FAILURE() << "Expected Save As button";
            dialog.reject();
        };
    }

    static Step name(QString name) {
        return [name = std::move(name)](QDialog& dialog) {
            auto* input = qobject_cast<QInputDialog*>(&dialog);
            if (not input) {
                ADD_FAILURE() << "Expected an input dialog";
                dialog.reject();
                return;
            }
            input->setTextValue(name);
            input->accept();
        };
    }

    static Step cancel() {
        return [](QDialog& dialog) { dialog.reject(); };
    }

   private:
    std::deque<Step> m_steps;
    QTimer m_timer;
};

}  // namespace sl::editor::test
