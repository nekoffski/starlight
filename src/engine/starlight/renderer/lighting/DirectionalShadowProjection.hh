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

class DirectionalShadowProjection : public kc::StaticClass {
   public:
    // Fits a finite right-handed 0..1 camera frustum. shadowDistance caps
    // view depth, and casterReach extends the fit toward the light.
    static Result<Mat4f> fit(
        const CameraMatrices& camera, const Vec3f& directionTo,
        const DirectionalShadowCoverage& coverage
    );

   private:
    using FrustumCorners = std::array<glm::dvec3, 8>;

    static Result<glm::dmat4> makeLightView(const Vec3f& directionTo);
    static bool isValidCamera(const CameraMatrices& camera);
    static Result<FrustumCorners> clippedFrustum(
        const glm::dmat4& clipToView, f64 shadowDistance
    );
    static Result<Mat4f> fitLightProjection(
        const FrustumCorners& corners, const glm::dmat4& viewToWorld,
        const glm::dmat4& worldToLight, f64 casterReach
    );
};

}  // namespace sl
