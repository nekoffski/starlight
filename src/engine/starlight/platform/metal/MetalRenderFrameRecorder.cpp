#include "MetalRenderFrameRecorder.hh"

#include "MetalRenderPass.hh"

namespace sl {

MetalRenderFrameRecorder::MetalRenderFrameRecorder(
    MetalResourcePool& resourcePool, MTL::CommandBuffer* commandBuffer
)
    : m_resourcePool(resourcePool), m_commandBuffer(commandBuffer) {}

Result<CA::MetalDrawable*> MetalRenderFrameRecorder::acquireSurface(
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

Result<MTL::Texture*> MetalRenderFrameRecorder::resolveTarget(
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
        "Metal texture render targets are not supported"
    );
}

Result<void> MetalRenderFrameRecorder::renderPass(
    const RenderPassDescription& description, const RenderPassCallback& record
) {
    if (description.depthAttachment &&
        description.colorAttachments.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Surface-backed depth requires a single surface color target"
        );
    }
    if (description.depthAttachment) {
        const auto& depth = *description.depthAttachment;
        const bool validClear = std::isfinite(depth.clearDepth) &&
                                depth.clearDepth >= 0.0f &&
                                depth.clearDepth <= 1.0f;
        if (depth.format != DepthFormat::depth32float || not validClear) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid depth attachment"
            );
        }
    }
    auto* renderPass = MTL::RenderPassDescriptor::renderPassDescriptor();

    for (u32 index = 0u; index < description.colorAttachments.size(); ++index) {
        const auto& source = description.colorAttachments[index];
        auto texture = resolveTarget(source.target);

        if (not texture) {
            return Error::unexpected(texture.error());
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

    if (description.depthAttachment) {
        const auto* surface = std::get_if<SurfaceHandle>(
            &description.colorAttachments.front().target
        );
        if (not surface) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unsupported depth target"
            );
        }
        const auto* color =
            renderPass->colorAttachments()->object(0)->texture();
        const auto depth = m_resourcePool.acquireDepthTexture(
            *surface, color->width(), color->height()
        );
        if (not depth) {
            return Error::unexpected(depth.error());
        }
        auto* attachment = renderPass->depthAttachment();
        attachment->setTexture(*depth);
        attachment->setLoadAction(MTL::LoadActionClear);
        attachment->setStoreAction(MTL::StoreActionDontCare);
        attachment->setClearDepth(description.depthAttachment->clearDepth);
    }

    auto* nativeEncoder = m_commandBuffer->renderCommandEncoder(renderPass);

    if (not nativeEncoder) {
        return Error::unexpected(
            ErrorCode::renderEncodingFailed,
            "Failed to create render command encoder"
        );
    }

    Opt<DepthFormat> depthFormat;
    if (description.depthAttachment) {
        depthFormat = description.depthAttachment->format;
    }
    MetalRenderPassEncoder encoder{m_resourcePool, nativeEncoder, depthFormat};
    return record(encoder);
}

void MetalRenderFrameRecorder::schedulePresentations() {
    for (const auto& surface : m_acquiredSurfaces) {
        m_commandBuffer->presentDrawable(surface.drawable);
    }
}

}  // namespace sl
