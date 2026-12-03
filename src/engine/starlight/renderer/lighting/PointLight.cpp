#include "PointLight.hh"

#include <cmath>

namespace sl {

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
    return {};
}

}  // namespace sl
