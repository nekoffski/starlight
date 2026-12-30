#include "StationDemo.hh"

#include <cmath>
#include <kcore/Unwrap.hh>
#include <utility>

#include "DemoRunner.hh"
#include "SkyboxAssets.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/core/Config.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/scene/Scene.hh"
#include "starlight/scene/SceneSerializer.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {
namespace {

Result<Entity> findMovingModel(Scene& scene, const Str& tag) {
    Opt<Entity> target;
    for (const auto& entity : scene.entitiesWith<Tag<Str>>()) {
        if (entity.get<Tag<Str>>().get() != tag) {
            continue;
        }
        if (target || not entity.read<ModelComponent>() ||
            not entity.read<Transform>()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Expected one model with transform and tag '{}'", tag
            );
        }
        target = entity;
    }
    if (not target) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing Station model '{}'", tag
        );
    }
    return *target;
}

}  // namespace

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
        if (auto setup = demo.setupLighting(app.assets(), **loaded);
            not setup) {
            log::error("Failed to set up Station lighting: {}", setup.error());
            return 1;
        }
        if (auto setup = demo.setupWestWindow(); not setup) {
            log::error("Failed to set up the west window: {}", setup.error());
            return 1;
        }
        if (auto setup = demo.setupMotion(); not setup) {
            log::error("Failed to set up Station motion: {}", setup.error());
            return 1;
        }
        return DemoRunner::loop(app, window, demo);
    };
    return DemoRunner::runWithWindow(runStation, config);
}

StationDemo::StationDemo(Application& app, WindowId windowId, Scene& scene)
    : m_scene(scene), m_controls(app.createEventBus()) {
    resetView();

    m_controls.on<KeyPressedEvent>([this, windowId](const auto& event) {
        if (event.window != windowId || event.repeat) {
            return;
        }
        if (event.key == Key::r) {
            resetView();
        } else if (event.key == Key::l) {
            m_windowTogglePending = not m_windowTogglePending;
        } else if (event.key == Key::o) {
            const bool enable = m_drawOptions.path == m_withoutOcclusion;
            m_drawOptions.path = enable ? m_withOcclusion : m_withoutOcclusion;
            log::info("SSAO {}", enable ? "enabled" : "disabled");
        }
    });
    m_controls.on<MouseWheelEvent>([this, windowId](const auto& event) {
        if (event.window == windowId) {
            m_scrollDelta += event.delta;
        }
    });
    log::info(
        "Two-finger swipe or right-drag to look around. "
        "WASD moves, Q/E lowers or raises. R resets the view. "
        "L toggles the west window. "
        "O toggles SSAO (starts enabled). Escape exits."
    );
}

Result<void> StationDemo::setupLighting(AssetSystem& assets, Scene& scene) {
    auto environment = assets.loadEnvironmentMap(
        sandboxPanoramaPath, EnvironmentFilter::specular
    );
    if (not environment) {
        return Error::unexpected(environment.error());
    }
    auto triangle =
        assets.createGeometry(ProceduralGeometry::fullscreenTriangle());
    if (not triangle) {
        return Error::unexpected(triangle.error());
    }
    auto skybox =
        SkyboxAssets::makeSkybox(assets, environment->radiance, *triangle);
    if (not skybox) {
        return Error::unexpected(skybox.error());
    }
    if (auto result = scene.setSkybox(*skybox); not result) {
        return result;
    }
    if (auto result = scene.setSpecularEnvironment(
            environment->radiance, skybox->sampler
        );
        not result) {
        return result;
    }
    constexpr Vec3f skyFill{1.65f, 1.95f, 2.35f};
    for (auto& coefficient : environment->diffuseIrradiance.coefficients) {
        coefficient *= skyFill;
    }
    auto fill = scene.setDiffuseIrradiance(environment->diffuseIrradiance);
    if (not fill) {
        return fill;
    }
    return setupRenderPath(assets, *triangle);
}

Result<void> StationDemo::setupRenderPath(
    AssetSystem& assets, const GeometryRef& triangle
) {
    const auto toneMapping =
        assets.loadShader("shaders/postprocess/tone_mapping.metallib");
    if (not toneMapping) {
        return Error::unexpected(toneMapping.error());
    }
    const auto heightFog =
        assets.loadShader("shaders/postprocess/height_fog.metallib");
    if (not heightFog) {
        return Error::unexpected(heightFog.error());
    }
    const auto bloomExtract =
        assets.loadShader("shaders/postprocess/bloom_extract.metallib");
    if (not bloomExtract) {
        return Error::unexpected(bloomExtract.error());
    }
    const auto bloomBlur =
        assets.loadShader("shaders/postprocess/bloom_blur.metallib");
    if (not bloomBlur) {
        return Error::unexpected(bloomBlur.error());
    }
    const auto material =
        assets.loadShader("shaders/metallic_roughness.metallib");
    if (not material) {
        return Error::unexpected(material.error());
    }
    const auto shadowed =
        assets.loadShader("shaders/metallic_roughness_shadowed.metallib");
    if (not shadowed) {
        return Error::unexpected(shadowed.error());
    }
    const auto depth = assets.loadShader("shaders/shadow_caster.metallib");
    if (not depth) {
        return Error::unexpected(depth.error());
    }
    const auto ambientDepth =
        assets.loadShader("shaders/ambient_depth.metallib");
    if (not ambientDepth) {
        return Error::unexpected(ambientDepth.error());
    }
    const auto ambientMaterial =
        assets.loadShader("shaders/metallic_roughness_ao.metallib");
    if (not ambientMaterial) {
        return Error::unexpected(ambientMaterial.error());
    }
    const auto ambientShadowed =
        assets.loadShader("shaders/metallic_roughness_shadowed_ao.metallib");
    if (not ambientShadowed) {
        return Error::unexpected(ambientShadowed.error());
    }

    if (auto ready = assets.waitForPending(); not ready) {
        return ready;
    }

    // Uploads can complete with a per-shader error even after the queue drains.
    const auto toneMappingHandle = toneMapping->handle();
    if (not toneMappingHandle) {
        return Error::unexpected(toneMappingHandle.error());
    }
    const auto heightFogHandle = heightFog->handle();
    if (not heightFogHandle) {
        return Error::unexpected(heightFogHandle.error());
    }
    const auto bloomExtractHandle = bloomExtract->handle();
    if (not bloomExtractHandle) {
        return Error::unexpected(bloomExtractHandle.error());
    }
    const auto bloomBlurHandle = bloomBlur->handle();
    if (not bloomBlurHandle) {
        return Error::unexpected(bloomBlurHandle.error());
    }
    const auto materialHandle = material->handle();
    if (not materialHandle) {
        return Error::unexpected(materialHandle.error());
    }
    const auto shadowedHandle = shadowed->handle();
    if (not shadowedHandle) {
        return Error::unexpected(shadowedHandle.error());
    }
    const auto depthHandle = depth->handle();
    if (not depthHandle) {
        return Error::unexpected(depthHandle.error());
    }
    const auto ambientDepthHandle = ambientDepth->handle();
    if (not ambientDepthHandle) {
        return Error::unexpected(ambientDepthHandle.error());
    }
    const auto ambientMaterialHandle = ambientMaterial->handle();
    if (not ambientMaterialHandle) {
        return Error::unexpected(ambientMaterialHandle.error());
    }
    const auto ambientShadowedHandle = ambientShadowed->handle();
    if (not ambientShadowedHandle) {
        return Error::unexpected(ambientShadowedHandle.error());
    }

    const ToneMappingSettings settings{
        .shader = *toneMappingHandle,
        .fullscreenTriangle = kc::unwrap(triangle.handle()),
        .exposure = 0.31f,
    };
    const HeightFogSettings fog{
        .shader = *heightFogHandle,
        .color = {0.95f, 1.12f, 1.38f},
        .density = 0.023f,
        .baseHeight = 1.8f,
        .heightFalloff = 0.22f,
        .maxDistance = 400.0f,
    };
    const BloomSettings bloom{
        .filters = {.extract = *bloomExtractHandle, .blur = *bloomBlurHandle},
        .strength = 0.18f,
    };
    const ForwardShadowSettings shadows{
        .rigidDepth = *depthHandle,
        .shaders =
            {{*materialHandle,
              {.supportsRigidDepth = true, .receiver = *shadowedHandle}}},
        .coverage = {.shadowDistance = 45.0f, .casterReach = 20.0f},
        .resolution = 2048,
        .filterDirectionalShadows = true,
        .directionalCascadeSplits = Vec2f{0.18f, 0.45f},
    };

    ForwardRenderPathBuilder builder;
    builder.useToneMapping(settings)
        .enableShadows(shadows)
        .enableHeightFog(fog)
        .enableBloom(bloom);
    const auto withoutOcclusion = builder.build();
    if (not withoutOcclusion) {
        return Error::unexpected(withoutOcclusion.error());
    }
    const AmbientOcclusionSettings occlusion{
        .depthShader = *ambientDepthHandle,
        .receivers =
            {{*materialHandle, *ambientMaterialHandle},
             {*shadowedHandle, *ambientShadowedHandle}},
        .radius = 0.5f,
        .strength = 0.65f,
    };
    const auto withOcclusion =
        builder.enableAmbientOcclusion(occlusion).build();
    if (not withOcclusion) {
        return Error::unexpected(withOcclusion.error());
    }

    m_toneMappingShader = *toneMapping;
    m_heightFogShader = *heightFog;
    m_bloomExtractShader = *bloomExtract;
    m_bloomBlurShader = *bloomBlur;
    m_materialShader = *material;
    m_shadowedShader = *shadowed;
    m_rigidDepthShader = *depth;
    m_ambientDepthShader = *ambientDepth;
    m_ambientMaterialShader = *ambientMaterial;
    m_ambientShadowedShader = *ambientShadowed;
    m_withoutOcclusion = *withoutOcclusion;
    m_withOcclusion = *withOcclusion;
    m_drawOptions.path = m_withOcclusion;
    return {};
}

Result<void> StationDemo::setupWestWindow() {
    const auto lit = m_scene.resources().model("window");
    if (not lit) {
        return Error::unexpected(lit.error());
    }
    const auto dark = m_scene.resources().model("window-dark");
    if (not dark) {
        return Error::unexpected(dark.error());
    }

    Opt<Entity> emitter;
    for (const auto& entity : m_scene.entitiesWith<Tag<Str>, Transform>()) {
        if (entity.get<Tag<Str>>().get() != "west-window") {
            continue;
        }

        if (entity.read<RectLightComponent>()) {
            if (emitter) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Multiple west window lights"
                );
            }
            emitter = entity;
            continue;
        }

        const auto pane = entity.read<ModelComponent>();
        if (not pane || pane->model != *lit) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid west window pane"
            );
        }
        m_westPanes.push_back(entity);
    }

    if (not emitter || m_westPanes.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing west window panes or light"
        );
    }

    m_westEmitter = *emitter;
    m_westLight = emitter->get<RectLightComponent>();
    m_windowLit = *lit;
    m_windowDark = *dark;
    return {};
}

Result<void> StationDemo::setWestWindowLit(bool lit) {
    auto light = m_westLight;
    if (not lit) {
        light.radiance = Vec3f{0.0f};
    }
    const ModelComponent glass{lit ? m_windowLit : m_windowDark};
    for (const auto& pane : m_westPanes) {
        if (auto changed = pane.set(glass); not changed) {
            return changed;
        }
    }
    if (auto changed = m_westEmitter.set(light); not changed) {
        return changed;
    }
    m_westWindowLit = lit;
    log::info("West window {}", lit ? "on" : "off");
    return {};
}

Result<void> StationDemo::setupMotion() {
    const auto beacon = findMovingModel(m_scene, "beacon");
    if (not beacon) {
        return Error::unexpected(beacon.error());
    }
    const auto dark = m_scene.resources().model("beacon-dark");
    if (not dark) {
        return Error::unexpected(dark.error());
    }

    const auto light = beacon->read<PointLightComponent>();
    if (not light) {
        return Error::unexpected(light.error());
    }

    const auto fan = findMovingModel(m_scene, "fan");
    if (not fan) {
        return Error::unexpected(fan.error());
    }

    m_fan = *fan;
    m_fanRest = m_fan.get<Transform>().entityToWorld();
    m_beacon = *beacon;
    m_beaconLight = *light;
    m_beaconLit = m_beacon.get<ModelComponent>().model;
    m_beaconDark = *dark;
    return {};
}

void StationDemo::resetView() {
    m_controller = FlyCameraController{};
    m_scrollDelta = Vec2f{0.0f};
    kc::unwrap(m_camera.setPose({
        .position = {0.0f, 1.6f, 22.0f},
        .pitchRadians = glm::radians(10.5f),
    }));
    kc::unwrap(m_camera.setProjection({
        .verticalFovRadians = glm::radians(48.0f),
    }));
}

Result<void> StationDemo::update(const Window& window, f32 deltaTime) {
    const FlyCameraInput input{
        .scrollDelta = std::exchange(m_scrollDelta, Vec2f{0.0f}),
        .keepHorizonLevel = true,
    };
    if (auto moved = m_controller.update(m_camera, window, deltaTime, input);
        not moved) {
        return moved;
    }

    if (m_windowTogglePending) {
        if (auto changed = setWestWindowLit(not m_westWindowLit); not changed) {
            return changed;
        }
        m_windowTogglePending = false;
    }

    constexpr f32 blinkPeriodSeconds = 2.0f;
    constexpr f32 pulseSeconds = 0.42f;
    m_beaconSeconds =
        std::fmod(m_beaconSeconds + deltaTime, blinkPeriodSeconds);
    const bool lit = m_beaconSeconds < pulseSeconds;
    const auto& lens = lit ? m_beaconLit : m_beaconDark;
    if (m_beacon.get<ModelComponent>().model != lens) {
        auto light = m_beaconLight;
        if (not lit) {
            light.intensity = 0.0f;
        }
        const auto changed = m_beacon.transaction([&](EntityWriter& writer) {
            writer.set(ModelComponent{lens});
            writer.set(light);
        });
        if (not changed) {
            return changed;
        }
    }

    constexpr f32 fanRadiansPerSecond = glm::radians(138.0f);
    m_fanRadians = std::fmod(
        m_fanRadians + deltaTime * fanRadiansPerSecond, glm::two_pi<f32>()
    );
    const auto fanToWorld =
        glm::rotate(m_fanRest, m_fanRadians, Vec3f{0.0f, 0.0f, 1.0f});
    return m_fan.set(Transform{fanToWorld});
}

Result<DrawOutcome> StationDemo::draw(
    Application& app, const RenderWindow& window
) const {
    return app.draw(window, m_scene, m_camera, m_drawOptions);
}

}  // namespace sl::sandbox
