#pragma once

#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct RectLight {
    Vec3f center{0.0f};
    // World-space half edges. Their cross product points toward the lit side.
    Vec3f halfWidth{0.5f, 0, 0};
    Vec3f halfHeight{0, 0.5f, 0};
    // Linear RGB emitted per unit projected area and solid angle.
    Vec3f radiance{1.0f};
    // Distance from the closest point on the rectangle in meters.
    f32 range{1.0f};

    Result<void> validate() const;
    bool operator==(const RectLight&) const = default;
};

}  // namespace sl
