#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "starlight/core/Core.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct SurfaceMapParameters {
    f32 normalScale{1.0f};
    u32 hasNormal{0};
    u32 hasMetallicRoughness{0};
    u32 hasEmissive{0};
};

static_assert(sizeof(SurfaceMapParameters) == 16);

struct MetallicRoughnessParameters {
    static constexpr std::string_view blockName = "surface";

    f32 perceptualRoughness{1.0f};
    f32 metallic{0.0f};
    std::array<f32, 2> padding{};
    Vec3f emissiveRadiance{0.0f};
    f32 emissivePadding{0.0f};
};

static_assert(offsetof(MetallicRoughnessParameters, metallic) == 4);
static_assert(offsetof(MetallicRoughnessParameters, padding) == 8);
static_assert(offsetof(MetallicRoughnessParameters, emissiveRadiance) == 16);
static_assert(offsetof(MetallicRoughnessParameters, emissivePadding) == 28);
static_assert(sizeof(MetallicRoughnessParameters) == 32);

}  // namespace sl
