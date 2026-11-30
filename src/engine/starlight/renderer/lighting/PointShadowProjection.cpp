#include "PointShadowProjection.hh"

#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/constants.hpp>
#include <limits>

namespace sl {
namespace {

struct FaceView {
    CubeFace face;
    glm::dvec3 forward;
    glm::dvec3 up;
};

// Right-handed views match the cube lookup after reflecting its Z direction.
constexpr std::array faceViews{
    FaceView{CubeFace::positiveX, {1, 0, 0}, {0, 1, 0}},
    FaceView{CubeFace::negativeX, {-1, 0, 0}, {0, 1, 0}},
    FaceView{CubeFace::positiveY, {0, 1, 0}, {0, 0, 1}},
    FaceView{CubeFace::negativeY, {0, -1, 0}, {0, 0, -1}},
    FaceView{CubeFace::positiveZ, {0, 0, -1}, {0, 1, 0}},
    FaceView{CubeFace::negativeZ, {0, 0, 1}, {0, 1, 0}},
};

}  // namespace

Result<PointShadowProjection::Faces> PointShadowProjection::make(
    const PointLight& light, f32 nearPlane
) {
    if (const auto r = light.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const bool validNear =
        std::isfinite(nearPlane) && nearPlane > 0 && nearPlane < light.range;
    if (not validNear) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Point shadow near plane must be positive and inside the light "
            "range"
        );
    }

    const auto projection = glm::perspectiveRH_ZO(
        glm::half_pi<f64>(), 1.0, f64(nearPlane), f64(light.range)
    );
    const glm::dvec3 position{light.position};
    constexpr glm::dvec4 floatLimit{std::numeric_limits<f32>::max()};

    Faces faces;
    for (u64 i = 0; i < faceViews.size(); ++i) {
        const auto& basis = faceViews[i];
        const auto rotation =
            glm::lookAtRH(glm::dvec3{0.0}, basis.forward, basis.up);
        const auto worldToClip =
            projection * glm::translate(rotation, -position);
        for (int column = 0; column < worldToClip.length(); ++column) {
            const bool withinFloatRange = glm::all(
                glm::lessThanEqual(glm::abs(worldToClip[column]), floatLimit)
            );
            if (not withinFloatRange) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Point shadow projection is out of range"
                );
            }
        }
        faces[i] = {basis.face, Mat4f{worldToClip}};
    }
    return faces;
}

}  // namespace sl
