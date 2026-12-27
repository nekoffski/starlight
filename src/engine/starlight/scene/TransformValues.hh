#pragma once

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct TransformValues {
    Vec3f position{0.0f};
    Vec3f rotationDegrees{0.0f};
    Vec3f scale{1.0f};

    Result<Mat4f> matrix() const;
    Result<TransformValues> withRotation(const Mat3f& rotation) const;
    static Result<TransformValues> fromMatrix(const Mat4f& matrix);
    bool operator==(const TransformValues&) const = default;
};

}  // namespace sl
