#include "Application.hh"

#include "starlight/window/Window.hh"

namespace sl {

Application::Application(const Config& config)
    : m_rendering(config),
      m_assets(config, m_rendering.createRendererProxy()) {}

EventBus Application::createEventBus() { return m_events.createBus(); }

RendererProxy Application::renderer() {
    return m_rendering.createRendererProxy();
}

Result<void> Application::pump(Window& window) {
    if (const auto r = m_assets.update(); not r) {
        return r;
    }

    window.pollEvents();
    m_events.dispatch();
    return {};
}

}  // namespace sl
