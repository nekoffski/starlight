#include "CameraMatrices.hh"

namespace sl {

bool CameraMatrices::hasFinitePerspective() const {
    const auto& view = worldToView;
    const auto& projection = viewToClip;
    if (not isFinite(view) || not isFinite(projection)) {
        return false;
    }

    const Vec4f viewLastRow{view[0].w, view[1].w, view[2].w, view[3].w};
    if (viewLastRow != Vec4f{0, 0, 0, 1}) {
        return false;
    }

    // Reciprocal eye depth must be constant across each clip plane.
    const bool parallelDepthPlanes =
        projection[0].z == 0 && projection[1].z == 0;

    // Forward, zero-to-one perspective with clip W equal to -view Z.
    const Vec4f clipW{
        projection[0].w, projection[1].w, projection[2].w, projection[3].w
    };
    const bool perspective = clipW == Vec4f{0, 0, -1, 0} &&
                             projection[3].x == 0 && projection[3].y == 0 &&
                             projection[2].z < -1 && projection[3].z < 0;

    return parallelDepthPlanes && perspective &&
           glm::determinant(Mat3d{view}) != 0 &&
           glm::determinant(Mat4d{projection}) != 0;
}

}  // namespace sl
