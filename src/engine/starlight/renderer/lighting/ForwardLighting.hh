#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <unordered_map>
#include <variant>

#include "DirectionalShadowProjection.hh"
#include "starlight/renderer/frame/RenderPath.hh"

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
    bool filterDirectionalShadows{false};
    // Fractions of the covered view depth. Omit for one directional map.
    Opt<Vec2f> directionalCascadeSplits;
};

struct Unshadowed {};

using ForwardLightingMode = std::variant<Unshadowed, ForwardShadowSettings>;

struct ForwardViewLighting {
    std::shared_ptr<const DrawGroupList> draws;
    std::vector<ShaderParameterBlock> parameters;
    std::vector<FrameDepthRead> shadowReads;
    std::vector<PassPlan> shadowPasses;
};

// Shared light parameters and environment bindings for every opaque view.
inline constexpr std::size_t forwardLightingBlockCount = 7;
using ForwardLightingBlocks =
    std::array<ShaderParameterBlock, forwardLightingBlockCount>;

struct ForwardLightingPlan {
    ForwardLightingBlocks parameters;
    std::vector<DepthTextureDescription> depthTextures;
    ShaderResourceDependencies resources;
    std::vector<PassPlan> sharedShadowPasses;
    // One entry per input view, in request order.
    std::vector<ForwardViewLighting> views;
};

Result<ForwardLightingPlan> planForwardLighting(
    RenderScene&& scene, std::span<const RenderView> views,
    const ForwardLightingMode& mode, const RenderPath::PrepareContext& context
);

}  // namespace sl
