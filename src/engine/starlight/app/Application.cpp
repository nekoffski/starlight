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
    const auto target = renderer().attachSurface(window);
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

    const auto r = renderer().detachSurface(m_window->target);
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
    return draw(
        renderWindow.target, renderWindow.window.drawableSize(), scene, camera,
        options
    );
}

Result<DrawOutcome> Application::draw(
    SurfaceHandle target, Vec2u drawableSize, const Scene& scene,
    const Camera& camera, const DrawOptions& options
) {
    log::expect(
        m_thread == std::this_thread::get_id(),
        "Application drawing requires the owning thread"
    );
    if (drawableSize.x == 0 || drawableSize.y == 0) {
        return DrawOutcome::zeroDrawableSize;
    }
    const auto matrices =
        camera.matrices(f32(drawableSize.x) / f32(drawableSize.y));
    if (not matrices) {
        return Error::unexpected(matrices.error());
    }

    RenderRequestBuilder builder;
    builder.setScene(scene)
        .addView(
            {.target = target,
             .camera = *matrices,
             .drawableSize = drawableSize}
        )
        .setClearColor(options.clearColor);
    if (const auto capturedBoxes =
            builder.setBoundingBoxes(scene, options.boundingBoxes);
        not capturedBoxes) {
        return Error::unexpected(capturedBoxes.error());
    }

    const auto request = builder.build();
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
