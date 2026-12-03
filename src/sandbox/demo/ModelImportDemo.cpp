#include "ModelImportDemo.hh"

#include <cmath>
#include <kcore/Unwrap.hh>
#include <string_view>

namespace sl::sandbox {
namespace {

constexpr std::string_view modelPath = "models/trail_marker/trail_marker.glb";
constexpr Vec3f orbitCenter{0.0f, 0.84f, 0.0f};

}  // namespace

ModelImportDemo::ModelImportDemo(Application& app, WindowId)
    : m_cameraController(orbitCenter) {
    auto& assets = app.assets();
    const auto shader =
        kc::unwrap(assets.loadShader("shaders/metallic_roughness.metallib"));
    kc::unwrap(assets.waitForPending());
    const auto model = kc::unwrap(assets.loadModel(modelPath, shader));

    const Mat4f identity{1.0f};
    const Vec3f up{0.0f, 1.0f, 0.0f};
    const auto left = glm::translate(identity, Vec3f{-1.04f, 0.0f, 0.0f});
    const auto right = glm::translate(identity, Vec3f{1.04f, 0.0f, 0.0f});
    kc::unwrap(m_scene.addModel(model, glm::rotate(left, -0.36f, up)));
    kc::unwrap(m_scene.addModel(model, glm::rotate(right, 0.18f, up)));
    kc::unwrap(m_scene.addDirectionalLight({
        .directionTo = {-0.42f, 0.82f, 1.0f},
        .intensity = 3.2f,
    }));

    const Vec3f cameraOffset{0.0f, 1.45f, 5.2f};
    kc::unwrap(m_camera.setPose({
        .position = orbitCenter + cameraOffset,
        .pitchRadians = -std::atan2(cameraOffset.y, cameraOffset.z),
    }));
    kc::unwrap(
        m_camera.setProjection({.verticalFovRadians = glm::radians(38.0f)})
    );
}

Result<void> ModelImportDemo::update(const Window& window, f32 deltaTime) {
    return m_cameraController.update(m_camera, window, deltaTime);
}

Result<DrawOutcome> ModelImportDemo::draw(
    Application& app, const RenderWindow& window
) const {
    return app.draw(
        window, m_scene, m_camera,
        {.clearColor = {0.034f, 0.060f, 0.084f, 1.0f}}
    );
}

}  // namespace sl::sandbox
