#pragma once

#include "LanternControls.hh"
#include "starlight/app/Application.hh"
#include "starlight/camera/OrbitCameraController.hh"
#include "starlight/scene/Scene.hh"

namespace sl::sandbox {

class ModelImportDemo {
   public:
    static int run(const kc::Path& input, const Opt<kc::Path>& output);

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    ModelImportDemo(
        Application& app, WindowId windowId, Scene& scene,
        LanternControls lantern
    );
    void configurePostprocess(AssetSystem& assets);

    Scene& m_scene;
    Opt<Skybox> m_skybox;
    LanternControls m_lantern;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;
    ShaderRef m_toneMappingShader;
    ShaderRef m_bloomExtractShader;
    ShaderRef m_bloomBlurShader;
    GeometryRef m_fullscreenTriangle;
    std::shared_ptr<const RenderPath> m_hdrPath;
    std::shared_ptr<const RenderPath> m_bloomPath;
    bool m_bloomEnabled{true};
    EventBus m_controls;
};

}  // namespace sl::sandbox
