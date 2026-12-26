#pragma once

#include "Math.hh"

namespace sl {

struct Segment3f {
    Vec3f start;
    Vec3f end;

    constexpr bool valid() const {
        return isFinite(start) && isFinite(end) && start != end;
    }
};

}  // namespace sl
