#pragma once

#include <memory>

#include "starlight/core/Core.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct DirectionalLight {
    Vec3f directionTo{0.0f, 1.0f, 0.0f};
    f32 intensity{1.0f};
};

using DirectionalLightRef = std::shared_ptr<const DirectionalLight>;

}  // namespace sl
