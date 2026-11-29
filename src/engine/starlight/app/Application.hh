#pragma once

#include <kcore/Concepts.hh>
#include <memory>

#include "starlight/asset/AssetSystem.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Error.hh"
#include "starlight/event/EventSystem.hh"
#include "starlight/renderer/RenderingSystem.hh"
#include "starlight/window/Window.hh"

namespace sl {

class Camera;
class Scene;

struct RenderWindow {
    Window& window;
    SurfaceHandle target;
};

enum class DrawOutcome { accepted, zeroDrawableSize, queueFull };

struct DrawOptions {
    Vec4f clearColor{1.0f};
    // An empty path uses the ordinary forward path.
    std::shared_ptr<const RenderPath> path;
};

class Application : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit Application(const Config& config);

    AssetSystem& assets() { return m_assets; }
    EventBus createEventBus();
    RendererProxy renderer();

    // The returned window and target are borrowed until close or destruction.
    Result<RenderWindow> openWindow();

    // Close early while the application is still running.
    Result<void> closeWindow();

    // Call once per host iteration on the main thread with a live window.
    Result<void> pump(Window& window);

    // Submit one view to the supplied window. Acceptance precedes GPU
    // recording.
    Result<DrawOutcome> draw(
        const RenderWindow& renderWindow, const Scene& scene,
        const Camera& camera, const DrawOptions& options = {}
    );

   private:
    struct WindowBinding {
        std::shared_ptr<Window> window;
        SurfaceHandle target;
    };

    EventSystem m_events;
    // Retire assets, stop rendering, then release the window on the main
    // thread.
    Opt<WindowBinding> m_window;
    RenderingSystem m_rendering;
    AssetSystem m_assets;
    bool m_pumping{false};
};

}  // namespace sl
