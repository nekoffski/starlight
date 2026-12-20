#pragma once

#include <kcore/Concepts.hh>

#include "starlight/math/CameraMatrices.hh"
#include "starlight/renderer/frame/RenderScene.hh"

namespace sl {

class SkyboxDrawBuilder : public kc::StaticClass {
   public:
    static Result<DrawGroup> makeDraw(
        const SkyboxBackground& skybox, const CameraMatrices& camera,
        const ShaderDescription& shader
    );
};

}  // namespace sl
