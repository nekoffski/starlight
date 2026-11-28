#pragma once

#include <kcore/Concepts.hh>
#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/rhi/RenderPass.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

class RenderGraph : public kc::NonCopyable, public kc::NonMovable {
    struct PassWrapper {
        RenderPassCallback record;
        std::vector<ColorAttachment> colorAttachments;
        Str label;
        Opt<DepthAttachment> depthAttachment;
    };

   public:
    void addRenderPass(
        RenderPassDescription description, RenderPassCallback record
    );

    Result<void> record(RenderPassRecorder& recorder);

   private:
    std::vector<PassWrapper> m_passes;
};

}  // namespace sl
