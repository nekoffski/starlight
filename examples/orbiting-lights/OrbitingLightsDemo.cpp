#include "OrbitingLightsDemo.hh"

#include <cmath>
#include <glm/gtc/constants.hpp>
#include <kcore/Unwrap.hh>
#include <ranges>

namespace sl::sandbox {
namespace {

constexpr Vec3f orbitCenter{0.0f, 1.1f, 0.0f};
constexpr f32 lightOrbitSpeed = 0.7f;

struct Orbit {
    f32 radius;
    f32 height;
    f32 phase;
    Vec3f color;

    Vec3f position(f32 angle) const {
        return {
            radius * std::sin(angle + phase), height,
            radius * std::cos(angle + phase)
        };
    }
};

constexpr std::array orbits{
    Orbit{3.3f, 2.4f, 0.65f, {1.0f, 0.26f, 0.06f}},
    Orbit{3.9f, 2.1f, 0.65f + glm::pi<f32>(), {0.08f, 0.42f, 1.0f}},
};

}  // namespace

OrbitingLightsDemo::OrbitingLightsDemo(Application& app, WindowId)
    : m_materialScene(app.assets(), MaterialScene::PointShadows::enabled),
      m_cameraController(orbitCenter) {
    for (auto [entity, orbit] : std::views::zip(m_lights, orbits)) {
        entity = kc::unwrap(m_materialScene.scene().addPointLight({
            .position = orbit.position(m_lightAngle),
            .color = orbit.color,
            .intensity = 10.0f,
            .range = 7.5f,
            .castsShadows = true,
        }));
    }

    const Vec3f cameraOffset{0.0f, 2.0f, 8.8f};
    kc::unwrap(m_camera.setPose({
        .position = orbitCenter + cameraOffset,
        .pitchRadians = -std::atan2(cameraOffset.y, cameraOffset.z),
    }));
    kc::unwrap(
        m_camera.setProjection({.verticalFovRadians = glm::radians(42.0f)})
    );
}

Result<void> OrbitingLightsDemo::update(const Window& window, f32 deltaTime) {
    if (const auto r = m_cameraController.update(m_camera, window, deltaTime);
        not r) {
        return r;
    }

    const auto angle = std::fmod(
        m_lightAngle + lightOrbitSpeed * deltaTime, glm::two_pi<f32>()
    );
    for (const auto [entity, orbit] : std::views::zip(m_lights, orbits)) {
        const auto transform = entity.read<Transform>();
        if (not transform) {
            return Error::unexpected(transform.error());
        }
        const auto moved = transform->withPosition(orbit.position(angle));
        if (not moved) {
            return Error::unexpected(moved.error());
        }
        const auto r = entity.set(*moved);
        if (not r) {
            return r;
        }
    }
    m_lightAngle = angle;
    return {};
}

Result<DrawOutcome> OrbitingLightsDemo::draw(
    Application& app, const RenderWindow& window
) const {
    return app.draw(
        window, m_materialScene.scene(), m_camera, m_materialScene.drawOptions()
    );
}

}  // namespace sl::sandbox
