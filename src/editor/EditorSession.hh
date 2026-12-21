#pragma once

#include <QTimer>
#include <memory>

#include "EditorRenderResources.hh"
#include "RenderPreferences.hh"
#include "project/Project.hh"
#include "project/ProjectAssets.hh"
#include "project/ProjectScenes.hh"
#include "scene/SceneDocument.hh"
#include "scene/SceneSession.hh"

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
    QString initializeRendering(
        const kc::Path& assetDirectory, const RenderSettings& settings
    );

    Project m_project;
    ProjectAssets m_assets;
    ProjectScenes m_scenes;
    std::unique_ptr<Application> m_engine;
    SceneSession m_scene;
    SceneDocument m_document;
    RenderPreferences m_renderPreferences;
    Opt<EditorRenderResources> m_renderResources;
    QTimer m_frameTimer;
    std::unique_ptr<MainWindow> m_window;
};

}  // namespace editor
}  // namespace sl
