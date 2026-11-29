#pragma once

#include <cstddef>
#include <string_view>

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct TransformParameters {
    static constexpr std::string_view blockName = "transform";

    Mat4f modelToWorld{1.0f};
    Mat4f normalToWorld{1.0f};

    static Result<TransformParameters> fromModelToWorld(const Mat4f& matrix);
};

static_assert(offsetof(TransformParameters, modelToWorld) == 0);
static_assert(offsetof(TransformParameters, normalToWorld) == 64);
static_assert(sizeof(TransformParameters) == 128);

}  // namespace sl
