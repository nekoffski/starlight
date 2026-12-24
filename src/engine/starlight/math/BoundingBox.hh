#pragma once

#include <limits>

#include "Math.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"

namespace sl {

// An empty box has inverted corners and contributes nothing to a union.
// Center and half-extents require a nonempty box.
struct BoundingBox {
    Vec3f min{std::numeric_limits<f32>::infinity()};
    Vec3f max{-std::numeric_limits<f32>::infinity()};

    bool empty() const { return glm::any(glm::greaterThan(min, max)); }

    static Result<BoundingBox> fromCenter(Vec3f center, Vec3f halfExtents) {
        const auto minCorner = center - halfExtents;
        const auto maxCorner = center + halfExtents;
        const bool validCorners = isFinite(minCorner) && isFinite(maxCorner);
        const bool nonnegativeExtents =
            glm::all(glm::greaterThanEqual(halfExtents, Vec3f{0}));
        if (not validCorners || not nonnegativeExtents) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid bounding box dimensions"
            );
        }
        return BoundingBox{minCorner, maxCorner};
    }

    Vec3f center() const {
        log::expect(not empty(), "Empty bounding box has no center");
        return min * 0.5f + max * 0.5f;
    }

    Vec3f halfExtents() const {
        log::expect(not empty(), "Empty bounding box has no half-extents");
        return max * 0.5f - min * 0.5f;
    }

    BoundingBox united(const BoundingBox& other) const {
        return {glm::min(min, other.min), glm::max(max, other.max)};
    }

    Result<BoundingBox> transformed(const Mat4f& localToTarget) const {
        if (empty()) {
            return BoundingBox{};
        }

        const bool affine = localToTarget[0].w == 0 &&
                            localToTarget[1].w == 0 &&
                            localToTarget[2].w == 0 && localToTarget[3].w == 1;
        if (not affine || not isFinite(localToTarget)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Bounding box transform must be finite and affine"
            );
        }
        constexpr u32 cornerCount = 1u << Vec3f::length();
        BoundingBox result;
        for (u32 corner = 0; corner < cornerCount; ++corner) {
            const Vec3f localCorner{
                corner & 1u ? max.x : min.x,
                corner & 2u ? max.y : min.y,
                corner & 4u ? max.z : min.z,
            };
            const Vec3f transformedCorner{
                localToTarget * Vec4f{localCorner, 1}
            };
            if (not isFinite(transformedCorner)) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Transformed bounding box is not finite"
                );
            }
            result = result.united({transformedCorner, transformedCorner});
        }
        return result;
    }
};

}  // namespace sl
