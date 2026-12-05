#include "Application.hh"

#include <kcore/Functional.hh>

#include "starlight/camera/Camera.hh"
#include "starlight/platform/sdl/SDLWindow.hh"
#include "starlight/scene/RenderRequestBuilder.hh"

namespace sl {

Application::Application(const Config& config)
    : m_rendering(config),
      m_assets(config, m_rendering.createRendererProxy()) {}

EventBus Application::createEventBus() { return m_events.createBus(); }

RendererProxy Application::renderer() {
    return m_rendering.createRendererProxy();
}

Result<RenderWindow> Application::openWindow() {
    log::expect(SDL_IsMainThread(), "Window opening requires the main thread");
    if (m_pumping || m_window) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Open a window outside the application pump with no window open"
        );
    }

    auto window = std::make_shared<SDLWindow>(createEventBus());
    const auto target = renderer().createRenderTarget(window);
    if (not target) {
        return Error::unexpected(target.error());
    }

    m_window.emplace(std::move(window), *target);
    return RenderWindow{*m_window->window, *target};
}

Result<void> Application::closeWindow() {
    log::expect(SDL_IsMainThread(), "Window closing requires the main thread");
    if (m_pumping) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Close the window after the application pump returns"
        );
    }
    if (not m_window) {
        return {};
    }

    const auto r = renderer().destroyRenderTarget(m_window->target);
    if (not r) {
        return r;
    }
    m_window.reset();
    return {};
}

Result<void> Application::pump(Window& window) {
    log::expect(SDL_IsMainThread(), "Event pumping requires the main thread");
    if (m_pumping) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Application pump is already active"
        );
    }
    m_pumping = true;
    KCORE_DEFER { m_pumping = false; };

    if (const auto r = m_assets.update(); not r) {
        return r;
    }

    window.pollEvents();
    m_events.dispatch();
    return {};
}

Result<DrawOutcome> Application::draw(
    const RenderWindow& renderWindow, const Scene& scene, const Camera& camera,
    const DrawOptions& options
) {
    log::expect(
        SDL_IsMainThread(), "Application drawing requires the main thread"
    );
    const auto size = renderWindow.window.drawableSize();
    if (size.x == 0 || size.y == 0) {
        return DrawOutcome::zeroDrawableSize;
    }
    const auto matrices = camera.matrices(f32(size.x) / f32(size.y));
    if (not matrices) {
        return Error::unexpected(matrices.error());
    }

    const auto request = RenderRequestBuilder{}
                             .setScene(scene)
                             .addView(
                                 {.target = renderWindow.target,
                                  .camera = *matrices,
                                  .drawableSize = size}
                             )
                             .setClearColor(options.clearColor)
                             .build();
    if (not request) {
        return Error::unexpected(request.error());
    }

    auto proxy = renderer();
    const auto r = options.path ? proxy.submit(*request, options.path)
                                : proxy.submit(*request);
    if (r) {
        return DrawOutcome::accepted;
    }
    if (r.error().code() == ErrorCode::tooManyFrameRequests) {
        return DrawOutcome::queueFull;
    }
    return Error::unexpected(r.error());
}

}  // namespace sl
