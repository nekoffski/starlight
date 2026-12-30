#include "RectLight.hh"

#include <cmath>

namespace sl {

Result<void> RectLight::validate() const {
    // The shader projects onto each edge using its squared length.
    const auto widthSquared = glm::dot(halfWidth, halfWidth);
    const auto heightSquared = glm::dot(halfHeight, halfHeight);
    const auto rangeSquared = range * range;
    const bool validDimensions = std::isnormal(widthSquared) &&
                                 std::isnormal(heightSquared) && range > 0 &&
                                 std::isnormal(rangeSquared);
    const bool validRadiance =
        isFinite(radiance) &&
        glm::all(glm::greaterThanEqual(radiance, Vec3f{0.0f}));
    if (not validDimensions || not validRadiance || not isFinite(center)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid rectangle light"
        );
    }

    constexpr f32 perpendicularTolerance = 1.0e-5f;
    const auto widthAxis = halfWidth / std::sqrt(widthSquared);
    const auto heightAxis = halfHeight / std::sqrt(heightSquared);
    if (std::abs(glm::dot(widthAxis, heightAxis)) > perpendicularTolerance) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Rectangle light edges must be perpendicular"
        );
    }
    return {};
}

}  // namespace sl
