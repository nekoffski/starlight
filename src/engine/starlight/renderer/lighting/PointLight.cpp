#include "PointLight.hh"

#include <cmath>

namespace sl {

Result<SpotCone::Cosines> SpotCone::cosines() const {
    if (not isFinite(directionFrom) || directionFrom == Vec3f{0.0f}) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid spot cone directionFrom"
        );
    }

    const bool validAngles = innerAngleDegrees >= 0 &&
                             innerAngleDegrees < outerAngleDegrees &&
                             outerAngleDegrees <= 90;
    if (not validAngles) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Spot cone requires 0 <= innerAngleDegrees < outerAngleDegrees <= "
            "90"
        );
    }

    const auto edgeCosine = [](f32 degrees) {
        // Keep a hemispherical cone exactly tangent to its base plane.
        if (degrees == 90) {
            return 0.0f;
        }
        return f32(std::cos(glm::radians(f64(degrees))));
    };
    const Cosines result{
        .inner = edgeCosine(innerAngleDegrees),
        .outer = edgeCosine(outerAngleDegrees),
    };
    if (result.inner <= result.outer) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Spot cone edges are indistinguishable"
        );
    }
    return result;
}

Result<void> PointLight::validate() const {
    const bool validPosition = isFinite(position);
    const bool validColor =
        glm::all(glm::greaterThanEqual(color, Vec3f{0.0f})) &&
        glm::all(glm::lessThanEqual(color, Vec3f{1.0f}));
    const bool validIntensity = std::isfinite(intensity) && intensity >= 0.0f;
    const bool validRange = std::isfinite(range) && range > 0.0f;
    const bool valid =
        validPosition && validColor && validIntensity && validRange;
    if (not valid) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid point light"
        );
    }

    if (cone) {
        const auto cosines = cone->cosines();
        if (not cosines) {
            return Error::unexpected(cosines.error());
        }
    }
    return {};
}

}  // namespace sl
