#include "ModelImportDemo.hh"

#include <algorithm>
#include <cmath>
#include <kcore/Unwrap.hh>
#include <string_view>
#include <variant>

#include "FullscreenTriangle.hh"
#include "SkyboxAssets.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frontend/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {
namespace {

constexpr std::string_view modelPath = "models/trail_marker/trail_marker.glb";
constexpr Vec3f orbitCenter{0.0f, 0.84f, 0.0f};
constexpr PointLightComponent lanternLight{
    .color = {1.0f, 0.40f, 0.12f},
    .intensity = 4.5f,
    .range = 3.4f,
    .castsShadows = false,
};

ModelRef makeLanternModel(const Model& marker, const MeshRef& lens) {
    auto nodes = marker.nodes();
    const auto housing = std::ranges::find(nodes, "Housing", &ModelNode::name);
    log::expect(housing != nodes.end(), "Trail marker requires a Housing node");
    const auto parent = static_cast<u32>(housing - nodes.begin());

    // The label faces +Z. Place the lens above the artwork with its front
    // slightly beyond the housing's local +Z surface at 0.31.
    const auto pose = glm::translate(Mat4f{1.0f}, Vec3f{0.0f, 0.40f, 0.33f});
    nodes.push_back({
        .name = "Lantern lens",
        .parent = parent,
        .localToParent = glm::scale(pose, Vec3f{0.30f, 0.09f, 0.035f}),
        .mesh = lens,
    });
    return kc::unwrap(Model::create(std::move(nodes)));
}

struct DemoModels {
    ModelRef marker;
    ModelRef lantern;
    ModelRef floor;
};

DemoModels makeModels(AssetSystem& assets, const ShaderRef& shader) {
    const auto geometry =
        kc::unwrap(assets.createGeometry(ProceduralGeometry::cube()));
    const auto texture = kc::unwrap(assets.createTexture({
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba8unormSrgb,
        .pixels = {255, 255, 255, 255},
    }));
    const auto sampler = kc::unwrap(assets.createSampler({}));
    kc::unwrap(assets.waitForPending());

    const auto marker = kc::unwrap(assets.loadModel(modelPath, shader));
    const auto makeMaterial = [&](const Vec4f& color,
                                  const MetallicRoughnessParameters& surface) {
        return kc::unwrap(
            MaterialBuilder{}
                .withShader(shader)
                .withBaseColorTexture(texture, sampler)
                .withBaseColor(color)
                .addParameter(
                    Str{MetallicRoughnessParameters::blockName}, surface
                )
                .build()
        );
    };
    const auto floor = makeMaterial({0.26f, 0.28f, 0.32f, 1.0f}, {});
    const MetallicRoughnessParameters lensSurface{
        .emissiveRadiance = {8.0f, 2.8f, 0.55f},
    };
    const auto lens = makeMaterial({0.12f, 0.06f, 0.02f, 1.0f}, lensSurface);
    const auto lensMesh =
        kc::unwrap(Mesh::create({{.geometry = geometry, .material = lens}}));
    return {
        .marker = marker,
        .lantern = makeLanternModel(*marker, lensMesh),
        .floor = kc::unwrap(Model::fromGeometry(geometry, floor, "Floor")),
    };
}

}  // namespace

ModelImportDemo::ModelImportDemo(Application& app, WindowId windowId)
    : m_cameraController(orbitCenter), m_controls(app.createEventBus()) {
    auto& assets = app.assets();
    const auto shader =
        kc::unwrap(assets.loadShader("shaders/metallic_roughness.metallib"));
    const auto models = makeModels(assets, shader);
    configurePostprocess(assets);
    m_skybox = loadSkybox(assets, m_fullscreenTriangle);
    kc::unwrap(m_scene.setSkybox(m_skybox));

    const Mat4f identity{1.0f};
    const Vec3f up{0.0f, 1.0f, 0.0f};
    const auto floorPose = glm::translate(identity, Vec3f{0.0f, -0.12f, 0.0f});
    kc::unwrap(m_scene.addModel(
        models.floor, glm::scale(floorPose, Vec3f{6.8f, 0.24f, 4.8f})
    ));
    kc::unwrap(m_scene.addModel(
        models.marker, glm::translate(identity, Vec3f{0.0f, -0.12f, -0.4f})
    ));

    const auto left = glm::translate(identity, Vec3f{-1.55f, 0.25f, 0.62f});
    m_lantern = kc::unwrap(m_scene.createEntity());
    kc::unwrap(m_lantern.add<Name>("Lantern"));
    kc::unwrap(m_lantern.add<Transform>(glm::rotate(left, -0.24f, up)));
    kc::unwrap(m_lantern.add<ModelComponent>(models.lantern));
    kc::unwrap(m_lantern.add<PointLightComponent>(lanternLight));
    kc::unwrap(m_scene.addDirectionalLight({
        .directionTo = {-0.42f, 0.82f, 1.0f},
        .intensity = 1.7f,
    }));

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
        if (event.key == Key::k) {
            if (std::holds_alternative<Skybox>(m_scene.background())) {
                kc::unwrap(m_scene.clearSkybox());
                log::info("Skybox disabled");
            } else {
                kc::unwrap(m_scene.setSkybox(m_skybox));
                log::info("Skybox enabled");
            }
            return;
        }
        const bool lanternControl = event.key == Key::space ||
                                    event.key == Key::l ||
                                    event.key == Key::backspace;
        if (not lanternControl) {
            return;
        }
        if (const auto r = editLantern(event.key); not r) {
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
    m_fullscreenTriangle =
        kc::unwrap(assets.createGeometry(fullscreenTriangle()));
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

Result<void> ModelImportDemo::editLantern(Key key) {
    const auto light = m_lantern.find<PointLightComponent>();
    if (not light) {
        log::info("Lantern selection has expired");
        return {};
    }

    if (key == Key::space) {
        auto transform = m_lantern.get<Transform>();
        auto& x = transform.entityToWorld[3].x;
        x = -x;
        const auto r = m_lantern.set(transform);
        if (r) {
            log::info("Lantern moved to x={:.2f}", x);
        }
        return r;
    }
    if (key == Key::l) {
        const bool attached = *light != nullptr;
        const auto r = m_lantern.transaction([attached](EntityWriter& writer) {
            if (attached) {
                writer.remove<PointLightComponent>();
            } else {
                writer.add<PointLightComponent>(lanternLight);
            }
            writer.set(Name{attached ? "Marker" : "Lantern"});
        });
        if (r) {
            log::info(
                "{} point light. Selection is {}",
                attached ? "Detached" : "Attached", m_lantern.get<Name>().get()
            );
        }
        return r;
    }

    const auto r = m_lantern.destroy();
    if (r) {
        log::info("Lantern entity deleted");
    }
    return r;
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
