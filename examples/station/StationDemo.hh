#pragma once

#include "starlight/app/Application.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/camera/EulerCamera.hh"
#include "starlight/camera/FlyCameraController.hh"

namespace sl::sandbox {

class StationDemo {
   public:
    static int run();

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    explicit StationDemo(
        Application& app, WindowId windowId, const Scene& scene
    );
    Result<void> setupLighting(AssetSystem& assets, Scene& scene);
    Result<void> setupRenderPath(
        AssetSystem& assets, const GeometryRef& triangle
    );
    void resetView();

    const Scene& m_scene;
    EulerCamera m_camera;
    FlyCameraController m_controller;
    EventBus m_controls;
    ShaderRef m_toneMappingShader;
    ShaderRef m_bloomExtractShader;
    ShaderRef m_bloomBlurShader;
    ShaderRef m_materialShader;
    ShaderRef m_shadowedShader;
    ShaderRef m_rigidDepthShader;
    DrawOptions m_drawOptions;
};

}  // namespace sl::sandbox
