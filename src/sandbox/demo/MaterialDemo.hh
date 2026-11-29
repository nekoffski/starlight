#pragma once

#include "../MaterialScene.hh"
#include "starlight/app/Application.hh"
#include "starlight/camera/OrbitCameraController.hh"

namespace sl::sandbox {

class MaterialDemo {
   public:
    explicit MaterialDemo(Application& app, WindowId);

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    MaterialScene m_materialScene;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;
};

}  // namespace sl::sandbox
