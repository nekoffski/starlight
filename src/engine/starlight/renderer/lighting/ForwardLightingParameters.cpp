#include "ForwardLightingParameters.hh"

#include <cmath>

#include "starlight/renderer/core/Texture.hh"

namespace sl {

ForwardLightLimits::ForwardLightLimits(const Config::Renderer& config)
    : directional(config.maxDirectionalLights),
      point(config.maxPointLights),
      directionalShadows(config.maxDirectionalShadowLights),
      pointShadows(config.maxPointShadowLights),
      rect(config.maxRectLights) {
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
    log::expect(
        rect <= ForwardRectLightParameters::capacity,
        "maxRectLights exceeds the shader capacity"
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

Result<ForwardRectLightParameters> ForwardRectLightParameters::fromLights(
    std::span<const RectLight> lights, u16 limit
) {
    if (lights.size() > limit || lights.size() > capacity) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Too many rectangle lights: {} (limit {})", lights.size(), limit
        );
    }

    ForwardRectLightParameters result;
    for (size_t i = 0; i < lights.size(); ++i) {
        const auto& light = lights[i];
        if (const auto r = light.validate(); not r) {
            return Error::unexpected(r.error());
        }
        result.lights[i] = {
            Vec4f{light.center, light.range},
            Vec4f{light.halfWidth, 0.0f},
            Vec4f{light.halfHeight, 0.0f},
            Vec4f{light.radiance, 0.0f},
        };
    }
    return result;
}

Result<ForwardDirectionalLightBlocks> ForwardDirectionalLightBlocks::fromLights(
    std::span<const DirectionalLightRef> lights, u16 limit
) {
    const auto parameters =
        ForwardDirectionalLightParameters::fromLights(lights, limit);
    if (not parameters) {
        return Error::unexpected(parameters.error());
    }

    ForwardDirectionalLightBlocks result{.parameters = *parameters};
    for (size_t i = 0; i < lights.size(); ++i) {
        result.colors.values[i] = Vec4f{lights[i]->color, 0.0f};
    }
    return result;
}

Result<ForwardPointLightBlocks> ForwardPointLightBlocks::fromLights(
    std::span<const PointLight> lights, u16 limit
) {
    const auto parameters =
        ForwardPointLightParameters::fromLights(lights, limit);
    if (not parameters) {
        return Error::unexpected(parameters.error());
    }

    ForwardPointLightBlocks result{.parameters = *parameters};
    for (size_t i = 0; i < lights.size(); ++i) {
        const auto& cone = lights[i].cone;
        if (not cone) {
            continue;
        }

        const auto cosines = cone->cosines();
        if (not cosines) {
            return Error::unexpected(cosines.error());
        }

        const Vec3f axis{glm::normalize(Vec3d{cone->directionFrom})};
        result.cones.records[i] = {
            .directionAndOuter = Vec4f{axis, cosines->outer},
            .innerAndPadding = Vec4f{cosines->inner, 0, 0, 0},
        };
    }
    return result;
}

}  // namespace sl
