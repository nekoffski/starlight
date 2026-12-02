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
    Scene m_scene;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;
};

}  // namespace sl::sandbox
