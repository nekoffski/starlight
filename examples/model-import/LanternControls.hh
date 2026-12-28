#pragma once

#include "starlight/scene/ecs/Registry.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl {
class Scene;

namespace sandbox {

class LanternControls {
   public:
    static Result<LanternControls> create(Scene& scene, WindowId window);
    Result<void> handle(const KeyPressedEvent& event) const;

   private:
    LanternControls(Entity lantern, WindowId window)
        : m_lantern(lantern), m_window(window) {}

    Entity m_lantern;
    WindowId m_window;
};

}  // namespace sandbox
}  // namespace sl
