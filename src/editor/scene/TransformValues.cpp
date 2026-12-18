#include "TransformValues.hh"

#include "starlight/renderer/core/TransformParameters.hh"

namespace sl::editor {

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

    if (const auto valid = TransformParameters::fromModelToWorld(result);
        not valid) {
        return Error::unexpected(valid.error());
    }
    return result;
}

}  // namespace sl::editor
