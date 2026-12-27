#pragma once

#include <cmath>

#include "Math.hh"
#include "starlight/core/Core.hh"

namespace sl {

struct Segment3f {
    Vec3f start;
    Vec3f end;

    Opt<Vec3f> intersectPlane(Vec3f point, Vec3f normal) const {
        const auto delta = Vec3d(end) - Vec3d(start);
        // Compare relative to both vector lengths so scaling the normal
        // does not change the parallelism test.
        constexpr f64 parallelTolerance = 1e-8;
        const auto denominator = glm::dot(delta, Vec3d(normal));
        if (not valid() || not isFinite(point) || not isFinite(normal) ||
            std::abs(denominator) <= parallelTolerance * glm::length(delta) *
                                         glm::length(Vec3d(normal))) {
            return {};
        }

        const auto fraction =
            glm::dot(Vec3d(point) - Vec3d(start), Vec3d(normal)) / denominator;
        if (fraction < 0 || fraction > 1) {
            return {};
        }
        return Vec3f(Vec3d(start) + fraction * delta);
    }

    constexpr bool valid() const {
        return isFinite(start) && isFinite(end) && start != end;
    }
};

}  // namespace sl
