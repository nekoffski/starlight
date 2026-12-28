#include "ShadowDemo.hh"

#include <algorithm>
#include <kcore/Unwrap.hh>
#include <memory>

#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/asset/Texture.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {

ShadowDemo::ShadowDemo(Application& app, WindowId windowId)
    : m_controls(app.createEventBus()) {
    auto& assets = app.assets();
    const auto litShader =
        kc::unwrap(assets.loadShader("shaders/simple.metallib"));
    const auto unlitShader =
        kc::unwrap(assets.loadShader("shaders/unlit.metallib"));
    m_rigidDepthShader =
        kc::unwrap(assets.loadShader("shaders/shadow_caster.metallib"));
    m_shadowedShader =
        kc::unwrap(assets.loadShader("shaders/shadowed.metallib"));

    const auto geometry =
        kc::unwrap(assets.createGeometry(ProceduralGeometry::cube()));
    const auto checkerboard = kc::unwrap(makeCheckerboard(64, 8));
    const auto texture = kc::unwrap(assets.createTexture(checkerboard));
    const auto sampler = kc::unwrap(assets.createSampler({}));
    kc::unwrap(assets.waitForPending());

    m_drawOptions.path =
        std::make_shared<const ForwardRenderPath>(ForwardShadowSettings{
            .rigidDepth = kc::unwrap(m_rigidDepthShader.handle()),
            .shaders =
                {
                    {kc::unwrap(litShader.handle()),
                     {.receiver = kc::unwrap(m_shadowedShader.handle())}},
                    {kc::unwrap(unlitShader.handle()),
                     {.supportsRigidDepth = true}},
                },
            .coverage = {.shadowDistance = 10.0f, .casterReach = 5.0f},
        });

    const auto floorMaterial = kc::unwrap(
        MaterialBuilder{}
            .withShader(litShader)
            .withBaseColorTexture(texture, sampler)
            .withBaseColor({0.65f, 0.58f, 0.48f, 1.0f})
            .build()
    );
    const auto cubeMaterial = kc::unwrap(
        MaterialBuilder{}
            .withShader(unlitShader)
            .withBaseColorTexture(texture, sampler)
            .withBaseColor({0.15f, 0.55f, 1.0f, 1.0f})
            .withShadowCasting()
            .build()
    );
    const auto floor =
        kc::unwrap(Model::fromGeometry(geometry, floorMaterial, "floor"));
    const auto cube =
        kc::unwrap(Model::fromGeometry(geometry, cubeMaterial, "cube"));

    kc::unwrap(m_scene.addDirectionalLight(
        {.directionTo = {-0.6f, 1.0f, -0.45f}, .intensity = 0.75f}
    ));
    m_cube = kc::unwrap(m_scene.addModel(cube));
    const auto floorToWorld =
        glm::translate(Mat4f{1.0f}, Vec3f{0.0f, -1.05f, 0.0f});
    kc::unwrap(m_scene.addModel(
        floor, glm::scale(floorToWorld, Vec3f{5.5f, 0.15f, 5.5f})
    ));

    kc::unwrap(m_camera.setPose({
        .position = {0.0f, 2.5f, 4.5f},
        .pitchRadians = glm::radians(-29.0f),
    }));
    m_controls.on<MouseButtonPressedEvent>([this, windowId](const auto& event) {
        if (event.window == windowId && event.button == MouseButton::left) {
            m_rotating = not m_rotating;
        }
    });
    m_controls.on<MouseWheelEvent>([this, windowId](const auto& event) {
        if (event.window == windowId) {
            constexpr f32 wheelScaleStep = 0.05f;
            m_scale = std::clamp(
                m_scale + event.delta.y * wheelScaleStep, 0.1f, 1.5f
            );
        }
    });
}

Result<void> ShadowDemo::update(const Window& window, f32 deltaTime) {
    const auto r = m_cameraController.update(m_camera, window, deltaTime);
    if (not r) {
        return r;
    }
    if (m_rotating) {
        m_angle += deltaTime;
    }

    auto modelToWorld = glm::translate(Mat4f{1.0f}, Vec3f{0.0f, 0.35f, 0.0f});
    modelToWorld = glm::rotate(
        modelToWorld, m_angle, glm::normalize(Vec3f{0.5f, 1.0f, 0.25f})
    );
    return m_scene.setModelTransform(
        m_cube, glm::scale(modelToWorld, Vec3f{m_scale})
    );
}

Result<DrawOutcome> ShadowDemo::draw(
    Application& app, const RenderWindow& window
) const {
    return app.draw(window, m_scene, m_camera, m_drawOptions);
}

}  // namespace sl::sandbox
