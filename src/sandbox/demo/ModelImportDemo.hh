#pragma once

#include "starlight/app/Application.hh"
#include "starlight/camera/OrbitCameraController.hh"
#include "starlight/scene/Scene.hh"

namespace sl::sandbox {

class ModelImportDemo {
   public:
    explicit ModelImportDemo(Application& app, WindowId);

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    Result<void> editLantern(Key key);

    Scene m_scene;
    Entity m_lantern;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;
    EventBus m_controls;
};

}  // namespace sl::sandbox
