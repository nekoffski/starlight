#pragma once

#include <QMainWindow>

#include "Workspace.hh"

namespace sl::editor {

class MainWindow final : public QMainWindow {
   public:
    MainWindow();

   protected:
    void closeEvent(QCloseEvent* event) override;

   private:
    Workspace* m_workspace;
};

}  // namespace sl::editor
