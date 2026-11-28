#include "DirectionalShadowProjection.hh"

#include <algorithm>
#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <limits>

namespace sl {

Result<Mat4f> DirectionalShadowProjection::fit(
    const CameraMatrices& camera, const Vec3f& directionTo,
    const DirectionalShadowCoverage& coverage
) {
    const bool validCoverage =
        std::isfinite(coverage.shadowDistance) && coverage.shadowDistance > 0 &&
        std::isfinite(coverage.casterReach) && coverage.casterReach >= 0;
    if (not validCoverage) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid directional shadow coverage"
        );
    }

    const auto worldToLight = makeLightView(directionTo);
    if (not worldToLight) {
        return Error::unexpected(worldToLight.error());
    }

    if (not isValidCamera(camera)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid camera matrices for shadows"
        );
    }

    const auto corners = clippedFrustum(
        glm::inverse(glm::dmat4{camera.viewToClip}), coverage.shadowDistance
    );
    if (not corners) {
        return Error::unexpected(corners.error());
    }

    const auto viewToWorld = glm::inverse(glm::dmat4{camera.worldToView});
    return fitLightProjection(
        *corners, viewToWorld, *worldToLight, coverage.casterReach
    );
}

Result<glm::dmat4> DirectionalShadowProjection::makeLightView(
    const Vec3f& directionTo
) {
    const glm::dvec3 direction{directionTo};
    const auto length = std::hypot(direction.x, direction.y, direction.z);
    if (not std::isfinite(length) || length <= 0.0) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shadow light direction"
        );
    }

    const auto towardLight = direction / length;
    const bool nearVertical = std::abs(towardLight.y) > 0.99;
    const auto up =
        nearVertical ? glm::dvec3{0.0, 0.0, 1.0} : glm::dvec3{0.0, 1.0, 0.0};
    return glm::lookAtRH(glm::dvec3{0.0}, -towardLight, up);
}

bool DirectionalShadowProjection::isValidCamera(const CameraMatrices& camera) {
    const auto& view = camera.worldToView;
    const glm::dmat4 worldToView{view};
    const auto& projection = camera.viewToClip;
    const glm::dmat4 viewToClip{projection};
    const bool affineView =
        view[0].w == 0 && view[1].w == 0 && view[2].w == 0 && view[3].w == 1;
    // Eye depth must be constant across each clip plane for this edge fit.
    const bool parallelDepthPlanes =
        projection[0].z == 0 && projection[1].z == 0 && projection[0].w == 0 &&
        projection[1].w == 0;
    return affineView && parallelDepthPlanes && isFinite(view) &&
           isFinite(projection) && glm::determinant(worldToView) != 0 &&
           glm::determinant(viewToClip) != 0;
}

Result<DirectionalShadowProjection::FrustumCorners>
DirectionalShadowProjection::clippedFrustum(
    const glm::dmat4& clipToView, f64 shadowDistance
) {
    FrustumCorners corners;
    u32 index = 0;
    for (const f64 y : {-1.0, 1.0}) {
        for (const f64 x : {-1.0, 1.0}) {
            const auto near = clipToView * glm::dvec4{x, y, 0.0, 1.0};
            const auto far = clipToView * glm::dvec4{x, y, 1.0, 1.0};
            const bool finiteCorners = near.w > 0.0 && far.w > 0.0;
            if (not finiteCorners) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Shadow fitting requires a finite camera frustum"
                );
            }

            const auto nearPoint = glm::dvec3{near} / near.w;
            const auto farPoint = glm::dvec3{far} / far.w;
            const f64 nearDepth = -nearPoint.z;
            const f64 farDepth = -farPoint.z;
            const f64 endDepth = std::min(farDepth, shadowDistance);
            const bool validDepth = nearDepth >= 0.0 && endDepth > nearDepth &&
                                    std::isfinite(farDepth);
            if (not validDepth) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Shadow distance must cover part of the camera frustum"
                );
            }

            const f64 fraction =
                (endDepth - nearDepth) / (farDepth - nearDepth);
            corners[index++] = nearPoint;
            corners[index++] = glm::mix(nearPoint, farPoint, fraction);
        }
    }
    return corners;
}

Result<Mat4f> DirectionalShadowProjection::fitLightProjection(
    const FrustumCorners& corners, const glm::dmat4& viewToWorld,
    const glm::dmat4& worldToLight, f64 casterReach
) {
    const auto viewToLight = worldToLight * viewToWorld;

    constexpr auto infinity = std::numeric_limits<f64>::infinity();
    glm::dvec3 min{infinity};
    glm::dvec3 max{-infinity};
    for (const auto& corner : corners) {
        const auto point = glm::dvec3{viewToLight * glm::dvec4{corner, 1.0}};
        if (glm::any(glm::isinf(point)) || glm::any(glm::isnan(point))) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Shadow frustum is out of range"
            );
        }
        min = glm::min(min, point);
        max = glm::max(max, point);
    }
    if (not glm::all(glm::greaterThan(max, min))) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Degenerate shadow projection bounds"
        );
    }

    // Light-space +Z points upstream. Extend only the near plane for casters.
    const auto lightToClip = glm::orthoRH_ZO(
        min.x, max.x, min.y, max.y, -max.z - casterReach, -min.z
    );
    const auto worldToClip = lightToClip * worldToLight;
    constexpr glm::dvec4 maxFloat{std::numeric_limits<f32>::max()};
    for (int i = 0; i < worldToClip.length(); ++i) {
        const auto& column = worldToClip[i];
        if (not glm::all(glm::lessThanEqual(glm::abs(column), maxFloat))) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Shadow projection is out of range"
            );
        }
    }
    return Mat4f{worldToClip};
}

}  // namespace sl
