#pragma once

#include "Math.hh"

namespace sl {

struct CameraMatrices {
    Mat4f worldToView{1.0f};
    Mat4f viewToClip{1.0f};

    Mat4f worldToClip() const { return viewToClip * worldToView; }

    bool hasFinitePerspective() const;
};

}  // namespace sl
