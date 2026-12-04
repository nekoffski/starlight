#pragma once

#include "Metal.hh"
#include "MetalFrameTextures.hh"
#include "MetalResourcePool.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

class MetalRenderPassRecorder : public RenderPassRecorder {
   private:
    struct AcquiredSurface {
        SurfaceHandle handle;
        CA::MetalDrawable* drawable;
        bool shouldPresent{false};
    };

   public:
    explicit MetalRenderPassRecorder(
        MetalResourcePool& resourcePool, MTL::CommandBuffer* commandBuffer,
        MetalFrameTextures& textures
    );

    Result<Vec2u> acquireDrawableSize(SurfaceHandle surface) override;

    Result<TextureHandle> acquireSampledDepthTexture(
        const DepthTextureDescription& description
    ) override;

    Result<TextureHandle> acquireSampledColorTexture(
        const ColorTextureDescription& description
    ) override;

    Result<void> renderPass(
        const RenderPassDescription& description,
        const RenderPassCallback& record
    ) override;

    void schedulePresentations();

   private:
    Result<CA::MetalDrawable*> acquireSurface(SurfaceHandle handle);
    Result<MTL::Texture*> resolveTarget(const RenderTarget& target);

    Result<MTL::Texture*> resolveDepthTarget(const RenderPassDescription& pass);
    Result<MTL::Texture*> resolveSurfaceDepth(
        std::span<const ColorAttachment> colorAttachments
    );
    Result<MTL::Texture*> resolveDepthTexture(
        TextureHandle handle, MTL::TextureType expectedType
    ) const;

    MetalResourcePool& m_resourcePool;
    MTL::CommandBuffer* m_commandBuffer;
    MetalFrameTextures& m_textures;
    std::vector<AcquiredSurface> m_acquiredSurfaces;
};

}  // namespace sl
