#pragma once

#include <memory>

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct DirectionalLight {
    Vec3f directionTo{0.0f, 1.0f, 0.0f};
    // Illuminance in lux on a surface facing the light.
    f32 intensity{1.0f};
    Vec3f color{1.0f};

    Result<void> validate() const;
};

using DirectionalLightRef = std::shared_ptr<const DirectionalLight>;

}  // namespace sl
