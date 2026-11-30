#pragma once

#include <cstddef>
#include <string_view>

#include "starlight/core/Core.hh"

namespace sl {

struct PointShadowParameters {
    static constexpr std::string_view blockName = "pointShadowParameters";

    f32 nearPlane{0.0f};
    f32 receiverBias{0.0f};
    u32 samplerIndex{0};
    u32 padding{0};
};

static_assert(offsetof(PointShadowParameters, samplerIndex) == 8);
static_assert(sizeof(PointShadowParameters) == 16);

}  // namespace sl
