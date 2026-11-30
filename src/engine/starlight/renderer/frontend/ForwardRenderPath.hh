#pragma once

#include <unordered_map>

#include "RenderPath.hh"
#include "starlight/renderer/lighting/DirectionalShadowProjection.hh"

namespace sl {

struct ForwardShadowShader {
    bool supportsRigidDepth{false};
    Opt<ShaderHandle> receiver;
};

struct ForwardPointShadowSettings {
    // The caller supplies a nearest, clamp-to-edge sampler.
    SamplerHandle sampler;
    u32 resolution{512};
    f32 nearPlane{0.05f};
    f32 receiverBias{0.01f};
};

struct ForwardShadowSettings {
    ShaderHandle rigidDepth;
    std::unordered_map<ShaderHandle, ForwardShadowShader> shaders;
    DirectionalShadowCoverage coverage;
    u32 resolution{1024};
    Opt<ForwardPointShadowSettings> point;
};

class ForwardRenderPath final : public RenderPath {
   public:
    ForwardRenderPath() = default;
    explicit ForwardRenderPath(const ForwardShadowSettings& shadows);

    Result<PreparedFrame> prepare(
        RenderRequest request, const ShaderLookup& lookupShader
    ) const override;

   private:
    Opt<ForwardShadowSettings> m_shadows;
};

}  // namespace sl
