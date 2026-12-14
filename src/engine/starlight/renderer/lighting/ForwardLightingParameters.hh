#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

#include "DirectionalLight.hh"
#include "PointLight.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Error.hh"

namespace sl {

struct ForwardLightLimits {
    explicit ForwardLightLimits(const Config::Renderer& config = {});
    u16 directional;
    u16 point;
    u16 directionalShadows;
    u16 pointShadows;
};

// Physical extents match the compiled Slang constant buffers.
struct ForwardDirectionalLightParameters {
    static constexpr std::string_view blockName = "forwardLighting";
    static constexpr u32 capacity = 64;
    std::array<Vec4f, capacity> lights{};
    static Result<ForwardDirectionalLightParameters> fromLights(
        std::span<const DirectionalLightRef> lights, u16 limit = capacity
    );
};

struct ForwardPointLightParameters {
    static constexpr std::string_view blockName = "forwardPointLight";
    static constexpr u32 capacity = 128;
    struct Record {
        Vec4f positionAndRange;
        Vec4f colorAndIntensity;
    };
    std::array<Record, capacity> lights{};
    static Result<ForwardPointLightParameters> fromLights(
        std::span<const PointLight> lights, u16 limit = capacity
    );
};

static_assert(sizeof(ForwardDirectionalLightParameters) == 1024);
static_assert(sizeof(ForwardPointLightParameters) == 4096);
static_assert(
    offsetof(ForwardPointLightParameters::Record, colorAndIntensity) == 16
);

}  // namespace sl
