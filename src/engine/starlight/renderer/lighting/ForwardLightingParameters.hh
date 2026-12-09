#pragma once

#include <cstddef>
#include <span>
#include <string_view>

#include "DirectionalLight.hh"
#include "PointLight.hh"
#include "starlight/core/Error.hh"

namespace sl {

struct ForwardDirectionalLightParameters {
    static constexpr std::string_view blockName = "forwardLighting";

    Vec3f directionTo{0.0f};
    f32 intensity{0.0f};

    static Result<ForwardDirectionalLightParameters> fromLights(
        std::span<const DirectionalLightRef> lights
    );
};

static_assert(offsetof(ForwardDirectionalLightParameters, intensity) == 12);
static_assert(sizeof(ForwardDirectionalLightParameters) == 16);

struct ForwardPointLightParameters {
    static constexpr std::string_view blockName = "forwardPointLight";

    Vec4f positionAndRange{0.0f};
    Vec4f colorAndIntensity{0.0f};

    static Result<ForwardPointLightParameters> fromLights(
        std::span<const PointLight> lights
    );
};

static_assert(offsetof(ForwardPointLightParameters, colorAndIntensity) == 16);
static_assert(sizeof(ForwardPointLightParameters) == 32);

}  // namespace sl
