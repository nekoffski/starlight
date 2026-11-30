#pragma once

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct PointLight {
    Vec3f position{0.0f};
    Vec3f color{1.0f};
    f32 intensity{1.0f};
    f32 range{1.0f};
    bool castsShadows{true};

    Result<void> validate() const;
};

}  // namespace sl
