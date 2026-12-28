#include "StationDemo.hh"

#include <kcore/Unwrap.hh>

#include "DemoRunner.hh"
#include "starlight/core/Config.hh"
#include "starlight/scene/SceneSerializer.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {

int StationDemo::run() {
    Config config;
    config.paths.assets = kc::Path{SL_STATION_ASSET_DIR};
    const auto path =
        kc::Path::join(config.paths.assets, "scenes/station.scene");

    auto runStation = [&path](Application& app, const RenderWindow& window) {
        SceneSerializer serializer{app.assets()};
        auto loaded = serializer.load(path);
        if (not loaded) {
            log::error(
                "Failed to load Station '{}': {}", path.str(), loaded.error()
            );
            return 1;
        }
        log::info("Loaded Station '{}'", path.str());
        StationDemo demo{app, window.window.id(), **loaded};
        return DemoRunner::loop(app, window, demo);
    };
    return DemoRunner::runWithWindow(runStation, config);
}

StationDemo::StationDemo(
    Application& app, WindowId windowId, const Scene& scene
)
    : m_scene(scene), m_controls(app.createEventBus()) {
    resetView();

    m_controls.on<KeyPressedEvent>([this, windowId](const auto& event) {
        if (event.window == windowId && event.key == Key::r &&
            not event.repeat) {
            resetView();
        }
    });
    log::info(
        "WASD moves, Q/E lowers or raises, Z/C rolls, right-drag looks around. "
        "R resets the view. Escape exits."
    );
}

void StationDemo::resetView() {
    m_controller = FlyCameraController{};
    kc::unwrap(m_camera.setPose({
        .position = {0.0f, 1.6f, 22.0f},
        .pitchRadians = glm::radians(10.5f),
    }));
    kc::unwrap(m_camera.setProjection({
        .verticalFovRadians = glm::radians(48.0f),
    }));
}

Result<void> StationDemo::update(const Window& window, f32 deltaTime) {
    return m_controller.update(m_camera, window, deltaTime);
}

Result<DrawOutcome> StationDemo::draw(
    Application& app, const RenderWindow& window
) const {
    const DrawOptions options{
        .clearColor = {0.22f, 0.32f, 0.44f, 1.0f},
    };
    return app.draw(window, m_scene, m_camera, options);
}

}  // namespace sl::sandbox
