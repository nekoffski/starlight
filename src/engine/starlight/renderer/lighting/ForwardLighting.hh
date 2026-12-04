#pragma once

#include <array>
#include <span>
#include <unordered_map>
#include <variant>

#include "DirectionalShadowProjection.hh"
#include "starlight/renderer/frontend/RenderPath.hh"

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

struct Unshadowed {};

using ForwardLightingMode = std::variant<Unshadowed, ForwardShadowSettings>;

struct ForwardDrawRange {
    u64 first{0};
    u64 count{0};
};

struct ForwardViewLighting {
    ForwardDrawRange draws;
    std::vector<ShaderParameterBlock> parameters;
    std::vector<FrameDepthRead> shadowReads;
    Opt<PreparedPass> shadowPass;
};

struct ForwardLightingPlan {
    std::vector<RenderItem> items;
    std::array<ShaderParameterBlock, 2> parameters;
    std::vector<DepthTextureDescription> depthTextures;
    ShaderResourceDependencies resources;
    std::vector<PreparedPass> sharedShadowPasses;
    // One entry per input view, in request order.
    std::vector<ForwardViewLighting> views;
};

Result<ForwardLightingPlan> planForwardLighting(
    RenderScene&& scene, std::span<const RenderView> views,
    const ForwardLightingMode& mode,
    const RenderPath::ShaderLookup& lookupShader
);

}  // namespace sl
