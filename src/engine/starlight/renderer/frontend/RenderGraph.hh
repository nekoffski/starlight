#pragma once

#include <kcore/Concepts.hh>
#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/rhi/RenderPass.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

enum class UnavailableSurfacePolicy { fail, skipPass };

struct FrameDepthId {
    u32 value;
};

struct FrameDepthOutput {
    FrameDepthId id;
    DepthTextureDescription texture;
    f32 clearDepth{1.0f};

    Result<void> validate() const;
};

struct FrameDepthRead {
    FrameDepthId id;
    Str parameterName;

    ShaderParameterBlock parameterBlock(u32 textureIndex) const;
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

    Result<void> record(RenderPassRecorder& recorder);

   private:
    std::vector<Pass> m_passes;
};

}  // namespace sl
