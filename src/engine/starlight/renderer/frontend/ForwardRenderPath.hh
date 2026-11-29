#pragma once

#include <unordered_map>

#include "RenderPath.hh"
#include "starlight/renderer/lighting/DirectionalShadowProjection.hh"

namespace sl {

struct ForwardShadowShader {
    bool supportsRigidDepth{false};
    Opt<ShaderHandle> receiver;
};

struct ForwardShadowSettings {
    ShaderHandle rigidDepth;
    std::unordered_map<ShaderHandle, ForwardShadowShader> shaders;
    DirectionalShadowCoverage coverage;
    u32 resolution{1024};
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
