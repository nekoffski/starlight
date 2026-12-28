#include "MaterialDemo.hh"

#include <algorithm>
#include <cmath>
#include <kcore/Unwrap.hh>
#include <memory>

#include "SkyboxAssets.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {
namespace {

constexpr Vec3f orbitCenter{0.0f, 1.1f, 0.0f};
constexpr i32 minExposureStops = -4;
constexpr i32 maxExposureStops = 4;

TextureUploadData highlightRampTexture() {
    constexpr u32 levels = 256;
    TextureUploadData ramp{
        .width = levels, .height = 1, .format = TextureFormat::rgba8unorm
    };
    ramp.pixels.reserve(levels * rgba8BytesPerPixel);
    for (u32 level = 0; level < levels; ++level) {
        const auto intensity = static_cast<u8>(level);
        ramp.pixels.insert(
            ramp.pixels.end(), {intensity, intensity, intensity, 255}
        );
    }
    return ramp;
}

ModelRef makeHighlightRamp(AssetSystem& assets) {
    const auto shader = kc::unwrap(assets.loadShader("shaders/unlit.metallib"));
    const auto texture =
        kc::unwrap(assets.createTexture(highlightRampTexture()));
    const auto sampler = kc::unwrap(assets.createSampler({
        .filter = TextureFilter::linear,
        .addressMode = TextureAddressMode::clampToEdge,
    }));
    const auto geometry =
        kc::unwrap(assets.createGeometry(ProceduralGeometry::cube()));
    kc::unwrap(assets.waitForPending());

    // Scale the linear texture so the ramp spans radiance from zero to four.
    const auto material = kc::unwrap(
        MaterialBuilder{}
            .withShader(shader)
            .withBaseColorTexture(texture, sampler)
            .withBaseColor({4.0f, 4.0f, 4.0f, 1.0f})
            .build()
    );
    return kc::unwrap(
        Model::fromGeometry(geometry, material, "Highlight ramp")
    );
}

}  // namespace

MaterialDemo::MaterialDemo(Application& app, WindowId windowId)
    : m_materialScene(app.assets(), MaterialScene::PointShadows::disabled),
      m_cameraController(orbitCenter),
      m_controls(app.createEventBus()) {
    auto& assets = app.assets();
    const auto ramp = makeHighlightRamp(assets);
    const auto placement = glm::translate(Mat4f{1.0f}, Vec3f{0.0f, 2.9f, 0.0f});
    kc::unwrap(m_materialScene.scene().addModel(
        ramp, glm::scale(placement, Vec3f{6.5f, 0.42f, 0.08f})
    ));
    kc::unwrap(m_materialScene.scene().addDirectionalLight({
        .directionTo = {-0.72f, 0.9f, 0.8f},
        .intensity = 1.55f,
    }));

    m_toneMappingShader = kc::unwrap(
        assets.loadShader("shaders/postprocess/tone_mapping.metallib")
    );
    m_fullscreenTriangle = kc::unwrap(
        assets.createGeometry(ProceduralGeometry::fullscreenTriangle())
    );
    const auto environment =
        kc::unwrap(assets.loadEnvironmentMap(sandboxPanoramaPath));
    const auto skybox = kc::unwrap(
        SkyboxAssets::makeSkybox(
            assets, environment.radiance, m_fullscreenTriangle
        )
    );
    auto& scene = m_materialScene.scene();
    kc::unwrap(scene.setSkybox(skybox));
    m_environmentIrradiance = environment.diffuseIrradiance;
    kc::unwrap(scene.setDiffuseIrradiance(m_environmentIrradiance));
    setExposureStops(0);

    const Vec3f cameraOffset{0.0f, 2.0f, 8.8f};
    kc::unwrap(m_camera.setPose(
        {.position = orbitCenter + cameraOffset,
         .pitchRadians = -std::atan2(cameraOffset.y, cameraOffset.z)}
    ));
    kc::unwrap(
        m_camera.setProjection({.verticalFovRadians = glm::radians(42.0f)})
    );

    m_controls.on<KeyPressedEvent>([this, windowId](const auto& event) {
        if (event.window == windowId && not event.repeat) {
            handleControl(event.key);
        }
    });
    log::info(
        "HDR enabled at 1x exposure. H toggles HDR, [ / ] adjust exposure, "
        "and I toggles diffuse environment lighting."
    );
}

void MaterialDemo::setExposureStops(i32 stops) {
    m_exposureStops = std::clamp(stops, minExposureStops, maxExposureStops);
    const ToneMappingSettings toneMapping{
        .shader = kc::unwrap(m_toneMappingShader.handle()),
        .fullscreenTriangle = kc::unwrap(m_fullscreenTriangle.handle()),
        .exposure = std::ldexp(1.0f, m_exposureStops),
    };
    ForwardRenderPathBuilder builder;
    builder.useToneMapping(toneMapping)
        .enableShadows(m_materialScene.shadowSettings());
    m_hdrOptions = m_materialScene.drawOptions();
    m_hdrOptions.path =
        std::make_shared<const ForwardRenderPath>(kc::unwrap(builder.build()));
}

void MaterialDemo::handleControl(Key key) {
    switch (key) {
        case Key::i: {
            auto& scene = m_materialScene.scene();
            if (m_environmentLightingEnabled) {
                kc::unwrap(scene.clearDiffuseIrradiance());
            } else {
                kc::unwrap(scene.setDiffuseIrradiance(m_environmentIrradiance));
            }
            m_environmentLightingEnabled = not m_environmentLightingEnabled;
            log::info(
                "Diffuse environment lighting {}",
                m_environmentLightingEnabled ? "enabled" : "disabled"
            );
            return;
        }
        case Key::h:
            m_output = m_output == Output::hdr ? Output::direct : Output::hdr;
            break;
        case Key::leftBracket:
            setExposureStops(m_exposureStops - 1);
            break;
        case Key::rightBracket:
            setExposureStops(m_exposureStops + 1);
            break;
        default:
            return;
    }
    log::info(
        "Output {}. HDR exposure {}x",
        m_output == Output::hdr ? "HDR" : "direct",
        std::ldexp(1.0f, m_exposureStops)
    );
}

Result<void> MaterialDemo::update(const Window& window, f32 deltaTime) {
    return m_cameraController.update(m_camera, window, deltaTime);
}

Result<DrawOutcome> MaterialDemo::draw(
    Application& app, const RenderWindow& window
) const {
    const auto& options =
        m_output == Output::hdr ? m_hdrOptions : m_materialScene.drawOptions();
    return app.draw(window, m_materialScene.scene(), m_camera, options);
}

}  // namespace sl::sandbox
