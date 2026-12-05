#pragma once

#include "../MaterialScene.hh"
#include "starlight/app/Application.hh"
#include "starlight/asset/Geometry.hh"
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
    enum class Output { hdr, direct };

    void setExposureStops(i32 stops);
    void handleControl(Key key);

    MaterialScene m_materialScene;
    EulerCamera m_camera;
    OrbitCameraController m_cameraController;
    ShaderRef m_toneMappingShader;
    GeometryRef m_fullscreenTriangle;
    DrawOptions m_hdrOptions;
    i32 m_exposureStops{0};
    Output m_output{Output::hdr};
    DiffuseIrradiance m_environmentIrradiance;
    bool m_environmentLightingEnabled{true};
    EventBus m_controls;
};

}  // namespace sl::sandbox
