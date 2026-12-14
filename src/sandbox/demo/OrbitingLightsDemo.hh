#pragma once

#include <array>

#include "../MaterialScene.hh"
#include "starlight/app/Application.hh"
#include "starlight/camera/OrbitCameraController.hh"

namespace sl::sandbox {

class OrbitingLightsDemo {
   public:
    explicit OrbitingLightsDemo(Application& app, WindowId);

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    MaterialScene m_materialScene;
    std::array<Entity, 2> m_lights;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;
    f32 m_lightAngle{0.0f};
};

}  // namespace sl::sandbox
