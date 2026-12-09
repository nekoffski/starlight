#include "ForwardLightingParameters.hh"

#include <cmath>

namespace sl {

Result<ForwardDirectionalLightParameters>
ForwardDirectionalLightParameters::fromLights(
    std::span<const DirectionalLightRef> lights
) {
    if (lights.size() > 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "The forward path supports one directional light"
        );
    }
    if (lights.empty()) {
        return ForwardDirectionalLightParameters{};
    }
    if (not lights.front()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Missing directional light reference"
        );
    }

    const auto& light = *lights.front();
    if (const auto r = light.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const glm::dvec3 direction{light.directionTo};
    const auto length = std::hypot(direction.x, direction.y, direction.z);

    return ForwardDirectionalLightParameters{
        .directionTo = Vec3f{direction / length}, .intensity = light.intensity
    };
}

Result<ForwardPointLightParameters> ForwardPointLightParameters::fromLights(
    std::span<const PointLight> lights
) {
    if (lights.size() > 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "The forward path supports one point light"
        );
    }
    if (lights.empty()) {
        return ForwardPointLightParameters{};
    }

    const auto& light = lights.front();
    if (const auto r = light.validate(); not r) {
        return Error::unexpected(r.error());
    }
    return ForwardPointLightParameters{
        .positionAndRange = Vec4f{light.position, light.range},
        .colorAndIntensity = Vec4f{light.color, light.intensity},
    };
}

}  // namespace sl
