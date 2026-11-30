#pragma once

#include <kcore/Concepts.hh>
#include <span>
#include <variant>
#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/rhi/RenderPass.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

enum class UnavailableSurfacePolicy { fail, skipPass };

struct FrameDepthId {
    u64 value;
};

struct FrameDepthOutput {
    struct WholeTexture2D {};

    FrameDepthId id;
    std::variant<WholeTexture2D, CubeFace> target{WholeTexture2D{}};
    f32 clearDepth{1.0f};

    Result<void> validate(
        std::span<const DepthTextureDescription> depthTextures
    ) const;
};

struct FrameDepthTextureIndex {
    u32 textureIndex{0};
    u32 available{0};
    u32 padding[2]{};
};

static_assert(sizeof(FrameDepthTextureIndex) == 16);

struct FrameDepthRead {
    FrameDepthId id;
    Str parameterName;
    TextureShape expectedShape{TextureShape::texture2D};

    Result<void> validate(
        std::span<const DepthTextureDescription> depthTextures
    ) const;
    ShaderParameterBlock parameterBlock(
        FrameDepthTextureIndex index = {}
    ) const;
};

struct FrameDepthBinding {
    TextureHandle texture;
    ShaderParameterBlock parameter;
};

struct RenderGraphPassDescription {
    Str label;
    std::vector<ColorAttachment> colorAttachments;
    Opt<DepthAttachment> depthAttachment;
    std::vector<TextureHandle> sampledDepthOutputs;
    UnavailableSurfacePolicy unavailableSurface{UnavailableSurfacePolicy::fail};
    Opt<FrameDepthOutput> frameDepthOutput;
    std::vector<FrameDepthRead> frameDepthReads;
};

// The resolved depth bindings are valid for the duration of the callback.
using RenderGraphPassCallback = kc::MoveOnlyFunction<
    Result<void>(RenderPassEncoder&, std::span<const FrameDepthBinding>)>;

class RenderGraph : public kc::NonCopyable, public kc::NonMovable {
    struct Pass {
        RenderGraphPassDescription description;
        RenderGraphPassCallback record;
    };

   public:
    void addRenderPass(
        RenderGraphPassDescription description, RenderGraphPassCallback record
    );

    Result<void> record(
        RenderPassRecorder& recorder,
        std::span<const DepthTextureDescription> depthTextures = {}
    );

   private:
    std::vector<Pass> m_passes;
};

}  // namespace sl
