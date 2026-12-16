#pragma once

#include <QDialog>

#include "project/Project.hh"

class QLabel;
class QLineEdit;

namespace sl::editor {

class NewProjectDialog final : public QDialog {
   public:
    explicit NewProjectDialog(QWidget* parent);

    Opt<Project> takeCreatedProject();

   private:
    void chooseLocation();
    void accept() override;

    QLineEdit* m_name;
    QLineEdit* m_location;
    QLabel* m_error;
    Opt<Project> m_createdProject;
};

}  // namespace sl::editor
