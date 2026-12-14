#pragma once

#include <QMainWindow>

#include "Workspace.hh"

namespace sl::editor {

class MainWindow final : public QMainWindow {
   public:
    explicit MainWindow(
        SceneSession& session, const QString& sceneTitle,
        Workspace::ViewportFactory createPrimaryViewport = {}
    );

   protected:
    void closeEvent(QCloseEvent* event) override;

   private:
    Workspace* m_workspace;
};

}  // namespace sl::editor
