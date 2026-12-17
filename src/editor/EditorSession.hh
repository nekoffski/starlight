#pragma once

#include <QTimer>
#include <memory>

#include "project/Project.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"
#include "scene/StarterScene.hh"

class QSettings;

namespace sl {

class Application;

namespace editor {

class MainWindow;

class EditorSession final {
   public:
    EditorSession(Project project, QSettings& settings);
    ~EditorSession();

   private:
    EditorSession(Project project, QSettings& settings, const Config& config);
    QString initializeStarterScene(const kc::Path& assetDirectory);

    Project m_project;
    ProjectAssets m_assets;
    std::unique_ptr<Application> m_engine;
    SceneSession m_scene;
    Opt<StarterPresentation> m_presentation;
    QTimer m_frameTimer;
    std::unique_ptr<MainWindow> m_window;
};

}  // namespace editor
}  // namespace sl
