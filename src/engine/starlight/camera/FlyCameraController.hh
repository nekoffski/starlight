#pragma once

#include "EulerCamera.hh"
#include "starlight/window/WindowTypes.hh"

namespace sl {

class Window;

struct FlyCameraInput {
    // Accumulated scroll since the last update, positive right and up.
    Vec2f scrollDelta{0.0f};
    bool keepHorizonLevel{false};
};

class FlyCameraController {
   public:
    Result<void> update(
        EulerCamera& camera, const Window& window, f32 deltaSeconds,
        const FlyCameraInput& input = {}
    );

   private:
    Vec2f mouseLookDelta(const Window& window);

    WindowId m_window{0};
    Opt<Vec2f> m_previousMousePosition;
};

}  // namespace sl
