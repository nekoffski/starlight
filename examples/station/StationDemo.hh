#pragma once

#include <memory>
#include <vector>

#include "starlight/app/Application.hh"
#include "starlight/asset/Model.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/camera/EulerCamera.hh"
#include "starlight/camera/FlyCameraController.hh"
#include "starlight/scene/SceneComponents.hh"
#include "starlight/scene/ecs/Registry.hh"

namespace sl::sandbox {

class StationDemo {
   public:
    static int run();

    Result<void> update(const Window& window, f32 deltaTime);
    Result<DrawOutcome> draw(
        Application& app, const RenderWindow& window
    ) const;

   private:
    explicit StationDemo(Application& app, WindowId windowId, Scene& scene);
    Result<void> setupLighting(AssetSystem& assets, Scene& scene);
    Result<void> setupRenderPath(
        AssetSystem& assets, const GeometryRef& triangle
    );
    Result<void> setupWestWindow();
    Result<void> setWestWindowLit(bool lit);
    Result<void> setupMotion();
    void resetView();

    Scene& m_scene;
    EulerCamera m_camera;
    FlyCameraController m_controller;
    Vec2f m_scrollDelta{0.0f};
    EventBus m_controls;

    std::vector<Entity> m_westPanes;
    Entity m_westEmitter;
    RectLightComponent m_westLight;
    ModelRef m_windowLit;
    ModelRef m_windowDark;
    bool m_westWindowLit{true};
    bool m_windowTogglePending{false};

    Entity m_fan;
    Mat4f m_fanRest{1.0f};
    f32 m_fanRadians{0.0f};
    Entity m_beacon;
    PointLightComponent m_beaconLight;
    ModelRef m_beaconLit;
    ModelRef m_beaconDark;
    f32 m_beaconSeconds{0.0f};

    ShaderRef m_toneMappingShader;
    ShaderRef m_heightFogShader;
    ShaderRef m_bloomExtractShader;
    ShaderRef m_bloomBlurShader;
    ShaderRef m_materialShader;
    ShaderRef m_shadowedShader;
    ShaderRef m_rigidDepthShader;
    ShaderRef m_ambientDepthShader;
    ShaderRef m_ambientMaterialShader;
    ShaderRef m_ambientShadowedShader;

    std::shared_ptr<const RenderPath> m_withOcclusion;
    std::shared_ptr<const RenderPath> m_withoutOcclusion;
    DrawOptions m_drawOptions;
};

}  // namespace sl::sandbox
