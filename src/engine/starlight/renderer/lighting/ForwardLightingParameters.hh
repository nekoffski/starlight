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

struct DirectionalShadowCascadeParameters {
    static constexpr std::string_view blockName = "directionalShadowCascades";
    struct MapRange {
        u32 first{};
        u32 count{};
        Vec2u padding{};
    };

    Vec4f viewDepth{};
    Vec4f ends{};
    Vec4f blendStarts{};
    std::array<MapRange, ForwardDirectionalLightParameters::capacity> lights{};
};

static_assert(sizeof(DirectionalShadowCascadeParameters) == 1072);
static_assert(offsetof(DirectionalShadowCascadeParameters, ends) == 16);
static_assert(offsetof(DirectionalShadowCascadeParameters, blendStarts) == 32);
static_assert(offsetof(DirectionalShadowCascadeParameters, lights) == 48);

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
