#include "MetalRenderPassRecorder.hh"

#include "MetalRenderPass.hh"

namespace sl {

MetalRenderPassRecorder::MetalRenderPassRecorder(
    MetalResourcePool& resourcePool, MTL::CommandBuffer* commandBuffer,
    MetalFrameDepthTextures& depthTextures
)
    : m_resourcePool(resourcePool),
      m_commandBuffer(commandBuffer),
      m_depthTextures(depthTextures) {}

Result<TextureHandle> MetalRenderPassRecorder::acquireSampledDepthTexture(
    const DepthTextureDescription& description
) {
    return m_depthTextures.acquire(description);
}

Result<CA::MetalDrawable*> MetalRenderPassRecorder::acquireSurface(
    SurfaceHandle handle
) {
    for (const auto& acquired : m_acquiredSurfaces) {
        if (acquired.handle == handle) {
            return acquired.drawable;
        }
    }

    auto layer = m_resourcePool.getSurface(handle);

    if (not layer) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Surface not found"
        );
    }

    auto* drawable = layer->nextDrawable();

    if (not drawable) {
        return Error::unexpected(
            ErrorCode::renderSurfaceNotDrawable,
            "Failed to acquire render surface drawable"
        );
    }

    m_acquiredSurfaces.push_back({handle, drawable});
    return drawable;
}

Result<MTL::Texture*> MetalRenderPassRecorder::resolveTarget(
    const RenderTarget& target
) {
    if (const auto* surface = std::get_if<SurfaceHandle>(&target)) {
        auto drawable = acquireSurface(*surface);

        if (not drawable) {
            return Error::unexpected(drawable.error());
        }

        return (*drawable)->texture();
    }

    return Error::unexpected(
        ErrorCode::renderEncodingFailed,
        "Metal color attachments require surface targets"
    );
}

Result<MTL::Texture*> MetalRenderPassRecorder::resolveDepthTarget(
    const RenderPassDescription& pass
) {
    const auto& depth = *pass.depthAttachment;
    const bool validClear = std::isfinite(depth.clearDepth) &&
                            depth.clearDepth >= 0 && depth.clearDepth <= 1;
    if (depth.format != DepthFormat::depth32float || not validClear) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth attachment"
        );
    }
    if (depth.texture) {
        auto* texture = m_resourcePool.getTexture(*depth.texture);
        if (not texture ||
            texture->pixelFormat() != MTL::PixelFormatDepth32Float) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid depth texture target"
            );
        }
        return texture;
    }
    if (pass.colorAttachments.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Surface-backed depth requires a single surface color target"
        );
    }
    const auto* surface =
        std::get_if<SurfaceHandle>(&pass.colorAttachments.front().target);
    if (not surface) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unsupported depth target"
        );
    }
    const auto drawable = acquireSurface(*surface);
    if (not drawable) {
        return Error::unexpected(drawable.error());
    }
    const auto* color = (*drawable)->texture();
    return m_resourcePool.acquireDepthTexture(
        *surface, color->width(), color->height()
    );
}

Result<void> MetalRenderPassRecorder::renderPass(
    const RenderPassDescription& description, const RenderPassCallback& record
) {
    if (description.colorAttachments.size() > metalMaxColorAttachments ||
        (description.colorAttachments.empty() &&
         not description.depthAttachment)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid render pass attachment count"
        );
    }
    auto* renderPass = MTL::RenderPassDescriptor::renderPassDescriptor();

    if (description.depthAttachment) {
        const auto depth = resolveDepthTarget(description);
        if (not depth) {
            return Error::unexpected(depth.error());
        }
        auto* attachment = renderPass->depthAttachment();
        attachment->setTexture(*depth);
        attachment->setLoadAction(MTL::LoadActionClear);
        attachment->setStoreAction(
            toMetal(description.depthAttachment->storeOp)
        );
        attachment->setClearDepth(description.depthAttachment->clearDepth);
    }

    for (u32 index = 0u; index < description.colorAttachments.size(); ++index) {
        const auto& source = description.colorAttachments[index];
        auto texture = resolveTarget(source.target);

        if (not texture) {
            return Error::unexpected(texture.error());
        }

        const auto* depth = renderPass->depthAttachment()->texture();
        if (depth && (depth->width() != (*texture)->width() ||
                      depth->height() != (*texture)->height())) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Depth and color target sizes must match"
            );
        }
        auto* attachment = renderPass->colorAttachments()->object(index);

        attachment->setTexture(*texture);
        attachment->setLoadAction(toMetal(source.loadOp));
        attachment->setStoreAction(toMetal(source.storeOp));
        attachment->setClearColor(
            MTL::ClearColor{
                source.clearColor.r, source.clearColor.g, source.clearColor.b,
                source.clearColor.a
            }
        );
    }

    auto* nativeEncoder = m_commandBuffer->renderCommandEncoder(renderPass);

    if (not nativeEncoder) {
        return Error::unexpected(
            ErrorCode::renderEncodingFailed,
            "Failed to create render command encoder"
        );
    }

    const auto depthTexture = description.depthAttachment
                                  ? description.depthAttachment->texture
                                  : std::nullopt;
    MetalRenderPassEncoder encoder{
        m_resourcePool, nativeEncoder, *renderPass, depthTexture
    };
    return record(encoder);
}

void MetalRenderPassRecorder::schedulePresentations() {
    for (const auto& surface : m_acquiredSurfaces) {
        m_commandBuffer->presentDrawable(surface.drawable);
    }
}

}  // namespace sl
