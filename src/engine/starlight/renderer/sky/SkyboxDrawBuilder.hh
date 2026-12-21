#pragma once

#include <kcore/Concepts.hh>

#include "starlight/math/CameraMatrices.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/frame/RenderScene.hh"

namespace sl {

class SkyboxDrawBuilder : public kc::StaticClass {
   public:
    static Result<void> validateShader(
        const SkyboxBackground& skybox, const VertexLayout& layout,
        ShaderInterfaceView shader
    );
    static Result<DrawGroup> makeDraw(
        const SkyboxBackground& skybox, const CameraMatrices& camera,
        const ShaderDescription& shader
    );

   private:
    static Result<void> validateGraphicsStages(ShaderInterfaceView shader);
};

}  // namespace sl
