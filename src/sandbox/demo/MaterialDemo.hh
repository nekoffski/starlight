#pragma once

#include "starlight/app/Application.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/camera/OrbitCameraController.hh"
#include "starlight/scene/Scene.hh"

namespace sl::sandbox {

class MaterialDemo {
   public:
    explicit MaterialDemo(Application& app, WindowId);

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    Scene m_scene;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;

    // The render path keeps handles for these shader variants.
    ShaderRef m_rigidDepthShader;
    ShaderRef m_shadowedShader;
    DrawOptions m_drawOptions{.clearColor = {0.025f, 0.035f, 0.06f, 1.0f}};
};

}  // namespace sl::sandbox
