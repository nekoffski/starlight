#pragma once

#include "starlight/app/Application.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/camera/OrbitCameraController.hh"
#include "starlight/scene/Scene.hh"

namespace sl::sandbox {

class ShadowDemo {
   public:
    explicit ShadowDemo(Application& app, WindowId windowId);

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    Scene m_scene;
    EntityId m_cube{0};
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;

    // The render path uses handles. These programs are not part of a material.
    ShaderRef m_rigidDepthShader;
    ShaderRef m_shadowedShader;
    DrawOptions m_drawOptions{.clearColor = {0.2f, 0.2f, 0.6f, 1.0f}};

    f32 m_scale{1.0f};
    f32 m_angle{0.0f};
    bool m_rotating{true};
    EventBus m_controls;
};

}  // namespace sl::sandbox
