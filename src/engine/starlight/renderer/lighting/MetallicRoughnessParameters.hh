#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "starlight/core/Core.hh"

namespace sl {

struct MetallicRoughnessParameters {
    static constexpr std::string_view blockName = "surface";

    f32 perceptualRoughness{1.0f};
    f32 metallic{0.0f};
    std::array<f32, 2> padding{};
};

static_assert(offsetof(MetallicRoughnessParameters, metallic) == 4);
static_assert(offsetof(MetallicRoughnessParameters, padding) == 8);
static_assert(sizeof(MetallicRoughnessParameters) == 16);

}  // namespace sl
