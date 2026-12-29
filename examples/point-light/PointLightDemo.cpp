#include "PointLightDemo.hh"

#include <cmath>
#include <glm/gtc/constants.hpp>
#include <kcore/Unwrap.hh>

namespace sl::sandbox {
namespace {

constexpr Vec3f orbitCenter{0.0f, 1.1f, 0.0f};
constexpr f32 lightOrbitRadius = 4.0f;
constexpr f32 lightHeight = 2.3f;
constexpr f32 lightOrbitSpeed = 0.7f;

Vec3f lightPosition(f32 angle) {
    return {
        lightOrbitRadius * std::sin(angle), lightHeight,
        lightOrbitRadius * std::cos(angle)
    };
}

}  // namespace

PointLightDemo::PointLightDemo(Application& app, WindowId)
    : m_materialScene(app.assets(), MaterialScene::PointShadows::enabled),
      m_cameraController(orbitCenter) {
    m_lightEntity = kc::unwrap(m_materialScene.scene().addPointLight({
        .position = lightPosition(m_lightAngle),
        .color = {0.22f, 0.55f, 1.0f},
        .intensity = 8.0f,
        .range = 6.5f,
    }));

    const Vec3f cameraOffset{0.0f, 2.0f, 8.8f};
    kc::unwrap(m_camera.setPose({
        .position = orbitCenter + cameraOffset,
        .pitchRadians = -std::atan2(cameraOffset.y, cameraOffset.z),
    }));
    kc::unwrap(
        m_camera.setProjection({.verticalFovRadians = glm::radians(42.0f)})
    );
}

Result<void> PointLightDemo::update(const Window& window, f32 deltaTime) {
    if (const auto r = m_cameraController.update(m_camera, window, deltaTime);
        not r) {
        return r;
    }

    const auto angle = std::fmod(
        m_lightAngle + lightOrbitSpeed * deltaTime, glm::two_pi<f32>()
    );
    const auto transform = m_lightEntity.read<Transform>();
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    const auto moved = transform->withPosition(lightPosition(angle));
    if (not moved) {
        return Error::unexpected(moved.error());
    }
    const auto r = m_lightEntity.set(*moved);
    if (not r) {
        return r;
    }
    m_lightAngle = angle;
    return {};
}

Result<DrawOutcome> PointLightDemo::draw(
    Application& app, const RenderWindow& window
) const {
    return app.draw(
        window, m_materialScene.scene(), m_camera, m_materialScene.drawOptions()
    );
}

}  // namespace sl::sandbox
