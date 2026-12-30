#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

#include "DirectionalLight.hh"
#include "PointLight.hh"
#include "RectLight.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Error.hh"

namespace sl {

struct ForwardLightLimits {
    explicit ForwardLightLimits(const Config::Renderer& config = {});
    u16 directional;
    u16 point;
    u16 directionalShadows;
    u16 pointShadows;
    u16 rect;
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

struct ForwardRectLightParameters {
    static constexpr std::string_view blockName = "forwardRectLights";
    static constexpr u32 capacity = 16;

    struct Record {
        Vec4f centerAndRange;
        Vec4f halfWidth;
        Vec4f halfHeight;
        Vec4f radiance;
    };

    std::array<Record, capacity> lights{};

    static Result<ForwardRectLightParameters> fromLights(
        std::span<const RectLight> lights, u16 limit = capacity
    );
};

static_assert(sizeof(ForwardRectLightParameters) == 1024);
static_assert(offsetof(ForwardRectLightParameters::Record, halfWidth) == 16);
static_assert(offsetof(ForwardRectLightParameters::Record, halfHeight) == 32);
static_assert(offsetof(ForwardRectLightParameters::Record, radiance) == 48);

struct ForwardDirectionalColors {
    static constexpr std::string_view blockName = "forwardDirectionalColors";

    std::array<Vec4f, ForwardDirectionalLightParameters::capacity> values{};
};

struct ForwardSpotCones {
    static constexpr std::string_view blockName = "forwardSpotCones";

    struct Record {
        Vec4f directionAndOuter;
        Vec4f innerAndPadding;
    };

    std::array<Record, ForwardPointLightParameters::capacity> records{};
};

struct ForwardDirectionalLightBlocks {
    ForwardDirectionalLightParameters parameters;
    ForwardDirectionalColors colors{};

    static Result<ForwardDirectionalLightBlocks> fromLights(
        std::span<const DirectionalLightRef> lights,
        u16 limit = ForwardDirectionalLightParameters::capacity
    );
};

struct ForwardPointLightBlocks {
    ForwardPointLightParameters parameters;
    ForwardSpotCones cones{};

    static Result<ForwardPointLightBlocks> fromLights(
        std::span<const PointLight> lights,
        u16 limit = ForwardPointLightParameters::capacity
    );
};

static_assert(sizeof(ForwardDirectionalColors) == 1024);
static_assert(sizeof(ForwardSpotCones) == 4096);
static_assert(offsetof(ForwardSpotCones::Record, innerAndPadding) == 16);
static_assert(sizeof(ForwardDirectionalLightParameters) == 1024);
static_assert(sizeof(ForwardPointLightParameters) == 4096);
static_assert(
    offsetof(ForwardPointLightParameters::Record, colorAndIntensity) == 16
);

}  // namespace sl
