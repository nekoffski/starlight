#include "ViewportCamera.hh"

#include <algorithm>
#include <cmath>

namespace sl::editor {
namespace {

constexpr f32 orbitRadiansPerPixel = 0.0075f;
constexpr f32 zoomPerStep = 0.18f;
constexpr f32 minDistance = 0.25f;
constexpr f32 maxDistance = 100.0f;
constexpr f32 maxElevation = glm::radians(89.0f);

}  // namespace

ViewportCamera::ViewportCamera() {
    log::expect(
        m_camera.setProjection({.verticalFovRadians = glm::radians(41.0f)})
    );
    log::expect(setOrbit(m_orbit));
}

Result<void> ViewportCamera::orbit(Vec2f delta) {
    auto orbit = m_orbit;
    orbit.yaw = std::remainder(
        orbit.yaw - delta.x * orbitRadiansPerPixel, glm::two_pi<f32>()
    );
    orbit.elevation = std::clamp(
        orbit.elevation + delta.y * orbitRadiansPerPixel, -maxElevation,
        maxElevation
    );
    return setOrbit(orbit);
}

Result<void> ViewportCamera::pan(Vec2f delta, f32 viewportHeight) {
    if (not std::isfinite(viewportHeight) || viewportHeight <= 0.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Camera pan requires a viewport height"
        );
    }
    const auto cameraToWorldRotation = glm::transpose(m_camera.viewMatrix());
    const Vec3f right{cameraToWorldRotation[0]};
    const Vec3f up{cameraToWorldRotation[1]};
    const auto fov = m_camera.projection().verticalFovRadians;
    const auto unitsPerPixel =
        2.0f * m_orbit.distance * std::tan(fov / 2.0f) / viewportHeight;
    auto orbit = m_orbit;
    orbit.pivot += (-right * delta.x + up * delta.y) * unitsPerPixel;
    return setOrbit(orbit);
}

Result<void> ViewportCamera::zoom(f32 steps) {
    auto orbit = m_orbit;
    orbit.distance = std::clamp(
        orbit.distance * std::exp(-steps * zoomPerStep), minDistance,
        maxDistance
    );
    return setOrbit(orbit);
}

Result<void> ViewportCamera::setOrbit(const Orbit& orbit) {
    const auto radius = orbit.distance * std::cos(orbit.elevation);
    const auto pose = m_camera.setPose({
        .position = orbit.pivot +
                    Vec3f{
                        radius * std::sin(orbit.yaw),
                        orbit.distance * std::sin(orbit.elevation),
                        radius * std::cos(orbit.yaw),
                    },
        .yawRadians = orbit.yaw,
        .pitchRadians = -orbit.elevation,
    });
    if (pose) {
        m_orbit = orbit;
    }
    return pose;
}

}  // namespace sl::editor
