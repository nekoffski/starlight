#include "ForwardLightingParameters.hh"

#include <cmath>

#include "starlight/renderer/core/Texture.hh"

namespace sl {

ForwardLightLimits::ForwardLightLimits(const Config::Renderer& config)
    : directional(config.maxDirectionalLights),
      point(config.maxPointLights),
      directionalShadows(config.maxDirectionalShadowLights),
      pointShadows(config.maxPointShadowLights) {
    log::expect(
        directionalShadows <= resourceTableCapacity,
        "maxDirectionalShadowLights exceeds the texture table capacity"
    );
    log::expect(
        pointShadows <= resourceTableCapacity,
        "maxPointShadowLights exceeds the texture table capacity"
    );
    log::expect(
        directional <= ForwardDirectionalLightParameters::capacity,
        "maxDirectionalLights exceeds the shader capacity"
    );
    log::expect(
        point <= ForwardPointLightParameters::capacity,
        "maxPointLights exceeds the shader capacity"
    );
}

Result<ForwardDirectionalLightParameters>
ForwardDirectionalLightParameters::fromLights(
    std::span<const DirectionalLightRef> lights, u16 limit
) {
    if (lights.size() > limit || lights.size() > capacity) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Too many directional lights: {} (limit {})", lights.size(), limit
        );
    }
    ForwardDirectionalLightParameters result;
    for (size_t i = 0; i < lights.size(); ++i) {
        if (not lights[i]) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Missing directional light reference"
            );
        }
        const auto& light = *lights[i];
        if (const auto r = light.validate(); not r) {
            return Error::unexpected(r.error());
        }
        const glm::dvec3 direction{light.directionTo};
        const auto length = std::hypot(direction.x, direction.y, direction.z);
        result.lights[i] = Vec4f{Vec3f{direction / length}, light.intensity};
    }
    return result;
}

Result<ForwardPointLightParameters> ForwardPointLightParameters::fromLights(
    std::span<const PointLight> lights, u16 limit
) {
    if (lights.size() > limit || lights.size() > capacity) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Too many point lights: {} (limit {})", lights.size(), limit
        );
    }
    ForwardPointLightParameters result;
    for (size_t i = 0; i < lights.size(); ++i) {
        const auto& light = lights[i];
        if (const auto r = light.validate(); not r) {
            return Error::unexpected(r.error());
        }
        result.lights[i] = {
            Vec4f{light.position, light.range},
            Vec4f{light.color, light.intensity}
        };
    }
    return result;
}

}  // namespace sl
