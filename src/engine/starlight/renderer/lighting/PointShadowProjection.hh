#pragma once

#include <array>
#include <kcore/Concepts.hh>

#include "PointLight.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct PointShadowFace {
    CubeFace face;
    Mat4f worldToClip;
};

class PointShadowProjection : public kc::StaticClass {
   public:
    using Faces = std::array<PointShadowFace, 6>;

    static Result<Faces> make(const PointLight& light, f32 nearPlane);
};

}  // namespace sl
