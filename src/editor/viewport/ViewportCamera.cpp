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

Result<ViewportProjection> ViewportCamera::projection(
    Vec2f size, Vec2u drawableSize
) const {
    const bool validSize = isFinite(size) && size.x > 0 && size.y > 0;
    if (not validSize || not drawableSize.x || not drawableSize.y) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid viewport extent"
        );
    }
    const auto camera = m_camera.matrices(f32(drawableSize.x) / drawableSize.y);
    if (not camera) {
        return Error::unexpected(camera.error());
    }
    return ViewportProjection{camera->worldToClip(), size, drawableSize};
}

Opt<Vec2f> ViewportProjection::project(Vec3f point) const {
    const auto clip = worldToClip * Vec4f(point, 1);
    if (not isFinite(clip) || clip.w <= 0 || clip.z < 0 || clip.z > clip.w) {
        return {};
    }
    return (Vec2f{clip.x, -clip.y} / clip.w + 1.f) * 0.5f * size;
}

Result<Segment3f> ViewportProjection::pickSegment(Vec2f position) const {
    const auto normalizedPosition = position / size;
    const auto drawableSize = pixels;
    const bool insideViewport =
        isFinite(normalizedPosition) &&
        glm::all(glm::greaterThanEqual(normalizedPosition, Vec2f{0})) &&
        glm::all(glm::lessThan(normalizedPosition, Vec2f{1}));
    const bool emptyDrawable = drawableSize.x == 0 || drawableSize.y == 0;
    if (not insideViewport || emptyDrawable) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid viewport position or drawable size"
        );
    }

    const auto pixelCenter =
        glm::floor(normalizedPosition * Vec2f{pixels}) + 0.5f;
    const auto center = pixelCenter / Vec2f{pixels};
    const auto clipX = 2.0 * center.x - 1;
    const auto clipY = 1 - 2.0 * center.y;
    const auto clipToWorld = glm::inverse(Mat4d{worldToClip});
    const auto unproject = [&](f64 depth) {
        const Vec4d clipPoint{clipX, clipY, depth, 1};
        const auto worldPoint = clipToWorld * clipPoint;
        return Vec3f{Vec3d{worldPoint} / worldPoint.w};
    };

    constexpr f64 nearDepth = 0;
    constexpr f64 farDepth = 1;
    const Segment3f segment{
        .start = unproject(nearDepth),
        .end = unproject(farDepth),
    };
    if (not segment.valid()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Cannot unproject viewport pixel"
        );
    }
    return segment;
}

Result<void> ViewportCamera::centerOn(Vec3f pivot) {
    auto orbit = m_orbit;
    orbit.pivot = pivot;
    return setOrbit(orbit);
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
    const Vec3f offset{
        radius * std::sin(orbit.yaw),
        orbit.distance * std::sin(orbit.elevation),
        radius * std::cos(orbit.yaw),
    };
    const auto pose = m_camera.setPose({
        .position = orbit.pivot + offset,
        .yawRadians = orbit.yaw,
        .pitchRadians = -orbit.elevation,
    });
    if (pose) {
        m_orbit = orbit;
    }
    return pose;
}

}  // namespace sl::editor
