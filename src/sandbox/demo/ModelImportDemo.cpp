#include "ModelImportDemo.hh"

#include <cmath>
#include <kcore/Unwrap.hh>

#include "../DemoRunner.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/scene/SceneSerializer.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {
namespace {
constexpr Vec3f orbitCenter{0.0f, 0.84f, 0.0f};
}  // namespace

int ModelImportDemo::run(const kc::Path& input, const Opt<kc::Path>& output) {
    return DemoRunner::runWithWindow([&](Application& app,
                                         const RenderWindow& window) {
        SceneSerializer sceneSerializer{app.assets()};
        auto loaded = sceneSerializer.load(input);
        if (not loaded) {
            log::error("Failed to load scene: {}", loaded.error());
            return 1;
        }
        auto& scene = **loaded;
        auto lantern = LanternControls::create(scene, window.window.id());
        if (not lantern) {
            log::error(
                "Invalid demo scene '{}': {}", input.str(), lantern.error()
            );
            return 1;
        }
        log::info("Loaded scene '{}'", input.str());
        ModelImportDemo demo{app, window.window.id(), scene, *lantern};
        const int result = DemoRunner::loop(app, window, demo);
        if (result == 0 && output) {
            if (auto saved = SceneSerializer::save(scene, *output); not saved) {
                log::error("Failed to save scene: {}", saved.error());
                return 1;
            }
            log::info("Saved scene '{}'", output->str());
        }
        return result;
    });
}

ModelImportDemo::ModelImportDemo(
    Application& app, WindowId windowId, Scene& scene, LanternControls lantern
)
    : m_scene(scene),
      m_lantern(lantern),
      m_cameraController(orbitCenter),
      m_controls(app.createEventBus()) {
    configurePostprocess(app.assets());
    if (const auto* active = std::get_if<Skybox>(&scene.background())) {
        m_skybox = *active;
    } else if (auto daylight = scene.resources().skybox("daylight")) {
        m_skybox = *daylight;
    }

    const Vec3f cameraOffset{0.0f, 2.1f, 5.85f};
    kc::unwrap(m_camera.setPose({
        .position = orbitCenter + cameraOffset,
        .pitchRadians = -std::atan2(cameraOffset.y, cameraOffset.z),
    }));
    kc::unwrap(
        m_camera.setProjection({.verticalFovRadians = glm::radians(38.0f)})
    );

    m_controls.on<KeyPressedEvent>([this, windowId](const auto& event) {
        if (event.window != windowId || event.repeat) {
            return;
        }
        if (event.key == Key::b) {
            m_bloomEnabled = not m_bloomEnabled;
            log::info("Bloom {}", m_bloomEnabled ? "enabled" : "disabled");
            return;
        }
        if (event.key == Key::k && m_skybox) {
            if (std::holds_alternative<Skybox>(m_scene.background())) {
                kc::unwrap(m_scene.clearSkybox());
                log::info("Skybox disabled");
            } else {
                kc::unwrap(m_scene.setSkybox(*m_skybox));
                log::info("Skybox enabled");
            }
            return;
        }
        if (const auto r = m_lantern.handle(event); not r) {
            log::error("Lantern edit failed: {}", r.error());
        }
    });
    log::info(
        "B toggles bloom. K toggles the skybox. Space moves the lantern. "
        "L toggles its light. Backspace deletes it."
    );
}

void ModelImportDemo::configurePostprocess(AssetSystem& assets) {
    m_toneMappingShader = kc::unwrap(
        assets.loadShader("shaders/postprocess/tone_mapping.metallib")
    );
    m_bloomExtractShader = kc::unwrap(
        assets.loadShader("shaders/postprocess/bloom_extract.metallib")
    );
    m_bloomBlurShader = kc::unwrap(
        assets.loadShader("shaders/postprocess/bloom_blur.metallib")
    );
    m_fullscreenTriangle = kc::unwrap(
        assets.createGeometry(ProceduralGeometry::fullscreenTriangle())
    );
    kc::unwrap(assets.waitForPending());

    const ToneMappingSettings toneMapping{
        .shader = kc::unwrap(m_toneMappingShader.handle()),
        .fullscreenTriangle = kc::unwrap(m_fullscreenTriangle.handle()),
    };
    const BloomSettings bloom{
        .filters =
            {.extract = kc::unwrap(m_bloomExtractShader.handle()),
             .blur = kc::unwrap(m_bloomBlurShader.handle())},
        .strength = 0.55f,
    };
    ForwardRenderPathBuilder builder;
    m_hdrPath = std::make_shared<const ForwardRenderPath>(
        kc::unwrap(builder.useToneMapping(toneMapping).build())
    );
    m_bloomPath = std::make_shared<const ForwardRenderPath>(
        kc::unwrap(builder.enableBloom(bloom).build())
    );
}

Result<void> ModelImportDemo::update(const Window& window, f32 deltaTime) {
    return m_cameraController.update(m_camera, window, deltaTime);
}

Result<DrawOutcome> ModelImportDemo::draw(
    Application& app, const RenderWindow& window
) const {
    const DrawOptions options{
        .clearColor = {0.034f, 0.060f, 0.084f, 1.0f},
        .path = m_bloomEnabled ? m_bloomPath : m_hdrPath,
    };
    return app.draw(window, m_scene, m_camera, options);
}

}  // namespace sl::sandbox
