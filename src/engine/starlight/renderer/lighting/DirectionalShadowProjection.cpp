#include "DirectionalShadowProjection.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <glm/ext/matrix_clip_space.hpp>
#include <limits>

namespace sl {
namespace {

// Allow half a texel of snapping and two texels of filter support per edge.
constexpr u32 cascadePadding = 5;
constexpr u32 tightFitResolution = 0;

}  // namespace

Result<Mat4f> DirectionalShadowProjection::fit(
    const CameraMatrices& camera, const Vec3f& directionTo,
    DirectionalShadowCoverage coverage
) {
    const auto frustum = prepareFrustum(camera, directionTo, coverage);
    if (not frustum) {
        return Error::unexpected(frustum.error());
    }
    return fitLightProjection(
        frustum->corners, frustum->viewToWorld, frustum->worldToLight,
        coverage.casterReach, tightFitResolution
    );
}

Result<DirectionalShadowCascades> DirectionalShadowProjection::fitCascades(
    const CameraMatrices& camera, const Vec3f& directionTo,
    DirectionalShadowCoverage coverage, Vec2f splits, u32 resolution
) {
    if (resolution <= cascadePadding) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shadow map too small for cascade padding"
        );
    }
    const auto frustum = prepareFrustum(camera, directionTo, coverage);
    if (not frustum) {
        return Error::unexpected(frustum.error());
    }
    auto cascades = splitFrustum(frustum->corners, splits);
    if (not cascades) {
        return Error::unexpected(cascades.error());
    }

    f64 start = -frustum->corners.front().z;
    for (u32 i = 0; i < DirectionalShadowCascades::count; ++i) {
        const auto slice =
            sliceFrustum(frustum->corners, start, cascades->ends[i]);
        const auto projection = fitLightProjection(
            slice, frustum->viewToWorld, frustum->worldToLight,
            coverage.casterReach, resolution
        );
        if (not projection) {
            return Error::unexpected(projection.error());
        }
        cascades->matrices[i] = *projection;
        start = cascades->blendStarts[i];
    }
    return cascades;
}

Result<DirectionalShadowProjection::Frustum>
DirectionalShadowProjection::prepareFrustum(
    const CameraMatrices& camera, const Vec3f& directionTo,
    DirectionalShadowCoverage coverage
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
        glm::inverse(Mat4d{camera.viewToClip}), coverage.shadowDistance
    );
    if (not corners) {
        return Error::unexpected(corners.error());
    }

    return Frustum{
        .corners = *corners,
        .viewToWorld = glm::inverse(Mat4d{camera.worldToView}),
        .worldToLight = *worldToLight,
    };
}

Result<DirectionalShadowCascades> DirectionalShadowProjection::splitFrustum(
    const FrustumCorners& corners, Vec2f splits
) {
    if (not(0.0f < splits.x && splits.x < splits.y && splits.y < 1.0f)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid directional cascade splits"
        );
    }

    constexpr f64 blendFraction = 0.1;
    const auto near = -corners[0].z;
    const auto far = -corners[1].z;
    const Vec3d fractions{splits.x, splits.y, 1.0};
    DirectionalShadowCascades cascades;
    f64 previous = near;
    for (u32 i = 0; i < DirectionalShadowCascades::count; ++i) {
        const auto end = std::lerp(near, far, fractions[i]);
        const auto start = std::lerp(end, previous, blendFraction);
        cascades.ends[i] = static_cast<f32>(end);
        cascades.blendStarts[i] = static_cast<f32>(start);
        const bool distinct = previous < cascades.blendStarts[i] &&
                              cascades.blendStarts[i] < cascades.ends[i];
        if (not distinct) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Degenerate directional cascade interval"
            );
        }
        previous = cascades.ends[i];
    }
    return cascades;
}

DirectionalShadowProjection::FrustumCorners
DirectionalShadowProjection::sliceFrustum(
    const FrustumCorners& corners, f64 start, f64 end
) {
    FrustumCorners slice;
    for (std::size_t i = 0; i < corners.size(); i += 2) {
        const auto& near = corners[i];
        const auto& far = corners[i + 1];
        const auto edge = (far - near) / (near.z - far.z);
        slice[i] = near + edge * (start + near.z);
        slice[i + 1] = near + edge * (end + near.z);
    }
    return slice;
}

Result<Mat4d> DirectionalShadowProjection::makeLightView(
    const Vec3f& directionTo
) {
    const Vec3d direction{directionTo};
    const auto length = std::hypot(direction.x, direction.y, direction.z);
    if (not std::isfinite(length) || length <= 0.0) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shadow light direction"
        );
    }

    const auto towardLight = direction / length;
    const bool nearVertical = std::abs(towardLight.y) > 0.99;
    const auto up = nearVertical ? Vec3d{0.0, 0.0, 1.0} : Vec3d{0.0, 1.0, 0.0};
    return glm::lookAtRH(Vec3d{0.0}, -towardLight, up);
}

bool DirectionalShadowProjection::isValidCamera(const CameraMatrices& camera) {
    const auto& view = camera.worldToView;
    const Mat4d worldToView{view};
    const auto& projection = camera.viewToClip;
    const Mat4d viewToClip{projection};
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
    const Mat4d& clipToView, f64 shadowDistance
) {
    FrustumCorners corners;
    u32 index = 0;
    for (const f64 y : {-1.0, 1.0}) {
        for (const f64 x : {-1.0, 1.0}) {
            const auto near = clipToView * Vec4d{x, y, 0.0, 1.0};
            const auto far = clipToView * Vec4d{x, y, 1.0, 1.0};
            const bool finiteCorners = near.w > 0.0 && far.w > 0.0;
            if (not finiteCorners) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Shadow fitting requires a finite camera frustum"
                );
            }

            const auto nearPoint = Vec3d{near} / near.w;
            const auto farPoint = Vec3d{far} / far.w;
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
    const FrustumCorners& corners, const Mat4d& viewToWorld,
    const Mat4d& worldToLight, f64 casterReach, u32 resolution
) {
    const auto viewToLight = worldToLight * viewToWorld;

    constexpr auto infinity = std::numeric_limits<f64>::infinity();
    Vec3d min{infinity};
    Vec3d max{-infinity};
    for (const auto& corner : corners) {
        const auto point = Vec3d{viewToLight * Vec4d{corner, 1.0}};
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

    if (resolution != tightFitResolution) {
        // A sphere keeps the texel scale independent of camera orientation.
        Vec3d center{0.0};
        for (const auto& corner : corners) {
            center += corner;
        }
        center /= static_cast<f64>(corners.size());

        f64 radius = 0.0;
        for (const auto& corner : corners) {
            const auto offset = Mat3d{viewToWorld} * (corner - center);
            radius = std::max(radius, glm::length(offset));
        }

        const auto texel = 2.0 * radius / (resolution - cascadePadding);
        const auto lightCenter = viewToLight * Vec4d{center, 1.0};
        const auto extent = 0.5 * resolution * texel;
        for (int axis : {0, 1}) {
            const auto snapped = std::round(lightCenter[axis] / texel) * texel;
            min[axis] = snapped - extent;
            max[axis] = snapped + extent;
        }
    }

    // Light-space +Z points upstream. Extend only the near plane for casters.
    const auto lightToClip = glm::orthoRH_ZO(
        min.x, max.x, min.y, max.y, -max.z - casterReach, -min.z
    );
    const auto worldToClip = lightToClip * worldToLight;
    constexpr Vec4d maxFloat{std::numeric_limits<f32>::max()};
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
