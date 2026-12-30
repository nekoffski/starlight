#pragma once

#include <array>
#include <kcore/Concepts.hh>

#include "starlight/core/Error.hh"
#include "starlight/math/CameraMatrices.hh"

namespace sl {

struct DirectionalShadowCoverage {
    f32 shadowDistance{0.0f};
    f32 casterReach{0.0f};
};

struct DirectionalShadowCascades {
    static constexpr u32 count = 3;
    std::array<Mat4f, count> matrices{};
    Vec3f ends{};
    Vec3f blendStarts{};
};

class DirectionalShadowProjection : public kc::StaticClass {
   public:
    // Fits a finite right-handed 0..1 camera frustum. shadowDistance caps
    // view depth, and casterReach extends the fit toward the light.
    static Result<Mat4f> fit(
        const CameraMatrices& camera, const Vec3f& directionTo,
        DirectionalShadowCoverage coverage
    );

    // Split fractions divide the covered camera depth into three slices.
    // Requires 0 < splits.x < splits.y < 1 and at least six texels per edge.
    static Result<DirectionalShadowCascades> fitCascades(
        const CameraMatrices& camera, const Vec3f& directionTo,
        DirectionalShadowCoverage coverage, Vec2f splits, u32 resolution
    );

   private:
    using FrustumCorners = std::array<Vec3d, 8>;

    struct Frustum {
        FrustumCorners corners;
        Mat4d viewToWorld;
        Mat4d worldToLight;
    };

    static Result<Frustum> prepareFrustum(
        const CameraMatrices& camera, const Vec3f& directionTo,
        DirectionalShadowCoverage coverage
    );
    static Result<Mat4d> makeLightView(const Vec3f& directionTo);
    static bool isValidCamera(const CameraMatrices& camera);
    static Result<FrustumCorners> clippedFrustum(
        const Mat4d& clipToView, f64 shadowDistance
    );
    static Result<DirectionalShadowCascades> splitFrustum(
        const FrustumCorners& corners, Vec2f splits
    );
    static FrustumCorners sliceFrustum(
        const FrustumCorners& corners, f64 start, f64 end
    );
    static Result<Mat4f> fitLightProjection(
        const FrustumCorners& corners, const Mat4d& viewToWorld,
        const Mat4d& worldToLight, f64 casterReach, u32 resolution
    );
};

}  // namespace sl
