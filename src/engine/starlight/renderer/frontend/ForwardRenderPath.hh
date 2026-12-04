#pragma once

#include "RenderPath.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"

namespace sl {

class ForwardRenderPath final : public RenderPath {
   public:
    ForwardRenderPath() = default;
    explicit ForwardRenderPath(const ForwardShadowSettings& shadows);
    explicit ForwardRenderPath(ForwardShadowSettings&& shadows);

    static ForwardRenderPath hdr(
        const ToneMappingSettings& toneMapping,
        ForwardLightingMode&& lighting = Unshadowed{}
    );

    Result<PreparedFrame> prepare(
        RenderRequest request, const ShaderLookup& lookupShader
    ) const override;

   private:
    struct SurfaceRecipe {};

    struct HdrRecipe {
        ToneMappingSettings toneMapping;
    };

    ForwardLightingMode m_lighting;
    std::variant<SurfaceRecipe, HdrRecipe> m_recipe;
};

}  // namespace sl
