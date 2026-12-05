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
    void configurePostprocess(AssetSystem& assets);
    Result<void> editLantern(Key key);

    Scene m_scene;
    Skybox m_skybox;
    Entity m_lantern;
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
