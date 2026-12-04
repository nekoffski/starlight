#pragma once

#include <kcore/Concepts.hh>
#include <kcore/Functional.hh>

#include "RenderPass.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

class RenderPassRecorder : public kc::NonCopyable, public kc::NonMovable {
   public:
    virtual ~RenderPassRecorder() = default;

    // Reserve the drawable for this recording and return its actual pixel size.
    virtual Result<Vec2u> acquireDrawableSize(SurfaceHandle surface) = 0;

    // Each acquisition returns a distinct handle within this frame's recording.
    // The backend retains the allocation through GPU completion.
    virtual Result<TextureHandle> acquireSampledDepthTexture(
        const DepthTextureDescription& description
    ) = 0;

    // Same frame-scoped ownership as depth, for a sampled color attachment.
    virtual Result<TextureHandle> acquireSampledColorTexture(
        const ColorTextureDescription& description
    ) = 0;

    // Record synchronously. The encoder and pass inputs are call-scoped.
    virtual Result<void> renderPass(
        const RenderPassDescription& description,
        const RenderPassCallback& record
    ) = 0;
};

}  // namespace sl
