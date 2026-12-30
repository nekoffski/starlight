#include "DirectionalLight.hh"

#include <cmath>

namespace sl {

Result<void> DirectionalLight::validate() const {
    const bool validDirection =
        isFinite(directionTo) && directionTo != Vec3f{0.0f};
    const bool validIntensity = std::isfinite(intensity) && intensity >= 0.0f;
    const bool validColor =
        glm::all(glm::greaterThanEqual(color, Vec3f{0.0f})) &&
        glm::all(glm::lessThanEqual(color, Vec3f{1.0f}));
    if (not validDirection || not validIntensity || not validColor) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid directional light"
        );
    }
    return {};
}

}  // namespace sl
