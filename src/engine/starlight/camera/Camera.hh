#pragma once

#include <kcore/Concepts.hh>

#include "starlight/core/Error.hh"
#include "starlight/math/CameraMatrices.hh"

namespace sl {

class Camera : public kc::NonCopyable, public kc::NonMovable {
   public:
    virtual ~Camera() = default;

    virtual Result<CameraMatrices> matrices(f32 aspectRatio) const = 0;
};

}  // namespace sl
