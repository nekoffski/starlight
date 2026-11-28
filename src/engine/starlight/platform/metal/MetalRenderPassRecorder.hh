#pragma once

#include "Metal.hh"
#include "MetalRenderFrameLatch.hh"
#include "MetalResourcePool.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

class MetalRenderPassRecorder : public RenderPassRecorder {
   private:
    struct AcquiredSurface {
        SurfaceHandle handle;
        CA::MetalDrawable* drawable;
    };

   public:
    explicit MetalRenderPassRecorder(
        MetalResourcePool& resourcePool, MTL::CommandBuffer* commandBuffer
    );

    Result<void> renderPass(
        const RenderPassDescription& description,
        const RenderPassCallback& record
    ) override;

    void schedulePresentations();

   private:
    Result<CA::MetalDrawable*> acquireSurface(SurfaceHandle handle);
    Result<MTL::Texture*> resolveTarget(const RenderTarget& target);

    Result<MTL::Texture*> resolveDepthTarget(const RenderPassDescription& pass);

    MetalResourcePool& m_resourcePool;
    MTL::CommandBuffer* m_commandBuffer;
    std::vector<AcquiredSurface> m_acquiredSurfaces;
};

}  // namespace sl
