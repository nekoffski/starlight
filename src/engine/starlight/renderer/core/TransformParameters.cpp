#include "TransformParameters.hh"

#include <limits>

namespace sl {

Result<TransformParameters> TransformParameters::fromModelToWorld(
    const Mat4f& matrix
) {
    const bool affine = matrix[0].w == 0.0f && matrix[1].w == 0.0f &&
                        matrix[2].w == 0.0f && matrix[3].w == 1.0f;
    if (not affine || not isFinite(matrix)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Model transform must be finite and affine"
        );
    }

    // Invert in double so small float scales survive the determinant
    // calculation.
    const glm::dmat3 linear{matrix};
    if (glm::determinant(linear) == 0.0) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Model transform must be invertible"
        );
    }

    const auto normal = glm::transpose(glm::inverse(linear));
    constexpr glm::dvec3 maxFloat{std::numeric_limits<f32>::max()};
    for (int i = 0; i < normal.length(); ++i) {
        if (not glm::all(glm::lessThanEqual(glm::abs(normal[i]), maxFloat))) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Model normal transform is out of range"
            );
        }
    }

    return TransformParameters{
        .modelToWorld = matrix, .normalToWorld = Mat4f{Mat3f{normal}}
    };
}

}  // namespace sl
