#pragma once

#include "RenderPath.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"

namespace sl {

class ForwardRenderPath final : public RenderPath {
   public:
    ForwardRenderPath() = default;
    explicit ForwardRenderPath(const ForwardShadowSettings& shadows);
    explicit ForwardRenderPath(ForwardShadowSettings&& shadows);

    Result<PreparedFrame> prepare(
        RenderRequest request, const ShaderLookup& lookupShader
    ) const override;

   private:
    ForwardLightingMode m_lighting;
};

}  // namespace sl
