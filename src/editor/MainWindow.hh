#pragma once

#include <QMainWindow>

#include "Workspace.hh"

class QSettings;

namespace sl::editor {

class MainWindow final : public QMainWindow {
   public:
    explicit MainWindow(
        SceneSession& session, ProjectAssets& assets, QSettings& settings,
        const QString& projectName, const QString& sceneTitle,
        Workspace::ViewportFactory createPrimaryViewport = {}
    );

   protected:
    void closeEvent(QCloseEvent* event) override;

   private:
    QSettings& m_settings;
    Workspace* m_workspace;
};

}  // namespace sl::editor
