#pragma once

#include <functional>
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

    using ShaderLookup = std::function<const ShaderDescription*(ShaderHandle)>;
    static Result<ForwardRenderPath> create(
        const ForwardShadowSettings& shadows, const ShaderLookup& lookupShader
    );

    Result<PreparedFrame> prepare(RenderRequest request) const override;

   private:
    explicit ForwardRenderPath(const ForwardShadowSettings& shadows);

    Opt<ForwardShadowSettings> m_shadows;
};

}  // namespace sl
