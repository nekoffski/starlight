#pragma once

#include <QMainWindow>

#include "Workspace.hh"

class QSettings;
class QLabel;

namespace sl::editor {

class SceneDocument;
class SceneFileActions;
class ProjectScenes;

class MainWindow final : public QMainWindow {
   public:
    explicit MainWindow(
        SceneSession& session, ProjectAssets& assets, SceneDocument& document,
        const ProjectScenes& scenes, QSettings& settings,
        const QString& projectName,
        Workspace::PanelFactory createPrimaryViewport = {},
        Workspace::PanelFactory createRenderSettings = {}
    );

   protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;

   private:
    void updateSceneTitle();

    QSettings& m_settings;
    SceneDocument& m_document;
    SceneFileActions* m_fileActions;
    QLabel* m_sceneTitle{};
    Workspace* m_workspace;
};

}  // namespace sl::editor
