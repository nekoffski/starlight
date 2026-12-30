#pragma once

#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct SpotCone {
    struct Cosines {
        f32 inner;
        f32 outer;
    };

    // World-space emission axis and half-angles measured from it.
    Vec3f directionFrom{0, -1, 0};
    f32 innerAngleDegrees{0};
    f32 outerAngleDegrees{45};

    Result<Cosines> cosines() const;
    bool operator==(const SpotCone&) const = default;
};

struct PointLight {
    Vec3f position{0.0f};
    Vec3f color{1.0f};
    // On-axis intensity in candela, with one world unit per meter.
    f32 intensity{1.0f};
    f32 range{1.0f};
    bool castsShadows{true};
    Opt<SpotCone> cone{};

    Result<void> validate() const;
};

}  // namespace sl
