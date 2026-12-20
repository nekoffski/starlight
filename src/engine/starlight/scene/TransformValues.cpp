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

    glm::dmat3 rotation(matrix);
    glm::dvec3 scale;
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
        .rotationDegrees = Vec3f(glm::degrees(glm::dvec3{x, y, z})),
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
        const auto difference =
            glm::dvec3((*recomposed)[i]) - glm::dvec3(matrix[i]);
        if (glm::length(difference) > std::abs(scale[i]) * relativeTolerance) {
            return invalid;
        }
    }
    return values;
}

}  // namespace sl
