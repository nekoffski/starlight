#pragma once

#include <memory>

#include "RenderPath.hh"
#include "starlight/renderer/lighting/AmbientOcclusion.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/renderer/postprocess/Bloom.hh"
#include "starlight/renderer/postprocess/HeightFog.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"

namespace sl {

class ForwardRenderPath final : public RenderPath {
   public:
    ForwardRenderPath() = default;
    explicit ForwardRenderPath(const ForwardShadowSettings& shadows);
    explicit ForwardRenderPath(ForwardShadowSettings&& shadows);

    Result<FramePlan> prepare(
        RenderRequest request, const PrepareContext& context
    ) const override;

   private:
    friend class ForwardRenderPathBuilder;

    struct SurfaceOutput {};
    struct ToneMappedOutput {
        ToneMappingSettings settings;
    };

    ForwardLightingMode m_lighting;
    std::variant<SurfaceOutput, ToneMappedOutput> m_output;
    BloomMode m_bloom;
    Opt<AmbientOcclusionSettings> m_ambientOcclusion;
    Opt<HeightFogSettings> m_heightFog;
};

class ForwardRenderPathBuilder {
   public:
    ForwardRenderPathBuilder& useSurfaceOutput();
    ForwardRenderPathBuilder& useToneMapping(
        const ToneMappingSettings& settings
    );
    ForwardRenderPathBuilder& enableShadows(
        const ForwardShadowSettings& settings
    );
    ForwardRenderPathBuilder& disableShadows();
    ForwardRenderPathBuilder& enableBloom(const BloomSettings& settings);
    ForwardRenderPathBuilder& disableBloom();
    ForwardRenderPathBuilder& enableAmbientOcclusion(
        const AmbientOcclusionSettings& settings
    );
    ForwardRenderPathBuilder& disableAmbientOcclusion();
    ForwardRenderPathBuilder& enableHeightFog(
        const HeightFogSettings& settings
    );
    ForwardRenderPathBuilder& disableHeightFog();

    // Each successful build shares an immutable snapshot of the configuration.
    Result<std::shared_ptr<const ForwardRenderPath>> build() const;

   private:
    ForwardRenderPath m_path;
};

}  // namespace sl
