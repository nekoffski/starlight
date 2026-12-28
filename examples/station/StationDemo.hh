#pragma once

#include "starlight/app/Application.hh"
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
    void resetView();

    const Scene& m_scene;
    EulerCamera m_camera;
    FlyCameraController m_controller;
    EventBus m_controls;
};

}  // namespace sl::sandbox
