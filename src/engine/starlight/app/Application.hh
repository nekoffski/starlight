#pragma once

#include <kcore/Concepts.hh>

#include "starlight/asset/AssetSystem.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Error.hh"
#include "starlight/event/EventSystem.hh"
#include "starlight/renderer/RenderingSystem.hh"

namespace sl {

class Window;

class Application : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit Application(const Config& config);

    AssetSystem& assets() { return m_assets; }
    EventBus createEventBus();
    RendererProxy renderer();

    // Call once per host iteration on the main thread with a live window.
    Result<void> pump(Window& window);

   private:
    EventSystem m_events;
    // Assets retire through the renderer during destruction.
    RenderingSystem m_rendering;
    AssetSystem m_assets;
};

}  // namespace sl
