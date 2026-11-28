#pragma once

#include <kcore/Concepts.hh>
#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/rhi/RenderPass.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

enum class UnavailableSurfacePolicy { fail, skipPass };

struct RenderGraphPassDescription {
    Str label;
    std::vector<ColorAttachment> colorAttachments;
    Opt<DepthAttachment> depthAttachment;
    std::vector<TextureHandle> sampledDepthOutputs;
    UnavailableSurfacePolicy unavailableSurface{UnavailableSurfacePolicy::fail};
};

class RenderGraph : public kc::NonCopyable, public kc::NonMovable {
    struct Pass {
        RenderGraphPassDescription description;
        RenderPassCallback record;
    };

   public:
    void addRenderPass(
        RenderGraphPassDescription description, RenderPassCallback record
    );

    Result<void> record(RenderPassRecorder& recorder);

   private:
    std::vector<Pass> m_passes;
};

}  // namespace sl
