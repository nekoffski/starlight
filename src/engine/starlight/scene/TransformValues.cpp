#include "TransformValues.hh"

#include <cmath>
#include <limits>

namespace sl {

Result<Mat4f> TransformValues::matrix() const {
    if (not isFinite(position) || not isFinite(rotationDegrees) ||
        not isFinite(scale)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Transform values must be finite"
        );
    }
    if (scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Transform scale must be nonzero"
        );
    }

    // Compose T * Rz * Ry * Rx * S: scale in local space, rotate around X,
    // Y, then Z, and finally translate into world space.
    const auto angles = glm::radians(rotationDegrees);
    auto result = glm::translate(Mat4f{1.0f}, position);
    result = glm::rotate(result, angles.z, Vec3f{0, 0, 1});
    result = glm::rotate(result, angles.y, Vec3f{0, 1, 0});
    result = glm::rotate(result, angles.x, Vec3f{1, 0, 0});
    result = glm::scale(result, scale);

    if (not isFinite(result)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Composed transform must be finite"
        );
    }
    return result;
}

Result<TransformValues> TransformValues::fromMatrix(const Mat4f& matrix) {
    const auto invalid = Error::unexpected(
        kc::ErrorCode::invalidArgument,
        "Transform matrix cannot be represented as editable TRS"
    );
    const bool affine = matrix[0].w == 0 && matrix[1].w == 0 &&
                        matrix[2].w == 0 && matrix[3].w == 1;
    if (not affine || not isFinite(matrix)) {
        return invalid;
    }

    Mat3d rotation(matrix);
    Vec3d scale;
    for (int i = 0; i < 3; ++i) {
        scale[i] = glm::length(rotation[i]);
        if (scale[i] == 0 || scale[i] > std::numeric_limits<f32>::max()) {
            return invalid;
        }
        rotation[i] /= scale[i];
    }
    // Use the X scale to represent a reflection deterministically.
    if (glm::determinant(rotation) < 0) {
        scale.x = -scale.x;
        rotation[0] = -rotation[0];
    }

    // At gimbal lock, choose zero X rotation and derive Z from the Y basis.
    constexpr double gimbalTolerance = 1e-7;
    const auto horizontal = std::hypot(rotation[0].x, rotation[0].y);
    const auto y = std::atan2(-rotation[0].z, horizontal);
    const auto x = horizontal > gimbalTolerance
                       ? std::atan2(rotation[1].z, rotation[2].z)
                       : 0.0;
    const auto z = horizontal > gimbalTolerance
                       ? std::atan2(rotation[0].y, rotation[0].x)
                       : std::atan2(-rotation[1].x, rotation[1].y);
    const TransformValues values{
        .position = Vec3f(matrix[3]),
        .rotationDegrees = Vec3f(glm::degrees(Vec3d{x, y, z})),
        .scale = Vec3f(scale)
    };

    // Check recomposition against each original basis length, independently
    // of the other axes. Allow for float trig and matrix rounding.
    constexpr double relativeTolerance = 2e-6;
    const auto recomposed = values.matrix();
    if (not recomposed) {
        return invalid;
    }
    for (int i = 0; i < 3; ++i) {
        const auto difference = Vec3d((*recomposed)[i]) - Vec3d(matrix[i]);
        if (glm::length(difference) > std::abs(scale[i]) * relativeTolerance) {
            return invalid;
        }
    }
    return values;
}

Result<TransformValues> TransformValues::withRotation(
    const Mat3f& rotation
) const {
    const auto derived = fromMatrix(Mat4f{rotation});
    if (not derived) {
        return Error::unexpected(derived.error());
    }

    auto result = *this;
    auto angles = derived->rotationDegrees;

    // At a pole X is free. Preserve its previous value and compensate in Z.
    constexpr f32 poleTolerance = 1e-7f;
    if (std::hypot(rotation[0].x, rotation[0].y) <= poleTolerance) {
        angles.x = rotationDegrees.x;
        angles.z += angles.y > 0 ? angles.x : -angles.x;
    }

    const auto nearest = [&](Vec3f candidate) {
        return candidate +
               360.f * glm::round((rotationDegrees - candidate) / 360.f);
    };

    const auto first = nearest(angles);
    const auto second =
        nearest({angles.x + 180, 180 - angles.y, angles.z + 180});

    const auto firstDistanceSquared = glm::length2(first - rotationDegrees);
    const auto secondDistanceSquared = glm::length2(second - rotationDegrees);
    result.rotationDegrees =
        firstDistanceSquared <= secondDistanceSquared ? first : second;

    // Compare each signed-scale-normalized column with its unit axis.
    constexpr f64 rotationTolerance = 2e-5;
    const auto matrixValue = result.matrix();
    if (not matrixValue) {
        return Error::unexpected(matrixValue.error());
    }

    for (int i = 0; i < 3; ++i) {
        const auto recomposedAxis = Vec3d((*matrixValue)[i]) / double(scale[i]);
        const auto axisError = glm::length(recomposedAxis - Vec3d(rotation[i]));
        if (axisError > rotationTolerance) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unrepresentable rotation"
            );
        }
    }
    return result;
}

}  // namespace sl
