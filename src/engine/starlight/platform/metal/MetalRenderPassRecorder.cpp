#include "MetalRenderPassRecorder.hh"

#include <algorithm>
#include <kcore/Functional.hh>

#include "MetalRenderPass.hh"

namespace sl {

MetalRenderPassRecorder::MetalRenderPassRecorder(
    MetalResourcePool& resourcePool, MTL::CommandBuffer* commandBuffer,
    MetalFrameTextures& textures
)
    : m_resourcePool(resourcePool),
      m_commandBuffer(commandBuffer),
      m_textures(textures) {}

Result<Vec2u> MetalRenderPassRecorder::acquireDrawableSize(
    SurfaceHandle surface
) {
    const auto drawable = acquireSurface(surface);
    if (not drawable) {
        return Error::unexpected(drawable.error());
    }
    const auto* texture = (*drawable)->texture();
    return Vec2u{u32(texture->width()), u32(texture->height())};
}

Result<TextureHandle> MetalRenderPassRecorder::acquireSampledDepthTexture(
    const DepthTextureDescription& description
) {
    return m_textures.acquire(description);
}

Result<TextureHandle> MetalRenderPassRecorder::acquireSampledColorTexture(
    const ColorTextureDescription& description
) {
    return m_textures.acquire(description);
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

    auto* texture = m_resourcePool.getTexture(std::get<TextureHandle>(target));
    const bool renderableColor =
        texture && texture->pixelFormat() == MTL::PixelFormatRGBA16Float &&
        texture->textureType() == MTL::TextureType2D &&
        (texture->usage() & MTL::TextureUsageRenderTarget) != 0;
    if (not renderableColor) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid color texture target"
        );
    }
    return texture;
}

Result<MTL::Texture*> MetalRenderPassRecorder::resolveDepthTexture(
    TextureHandle handle, MTL::TextureType expectedType
) const {
    auto* texture = m_resourcePool.getTexture(handle);
    if (not texture || texture->pixelFormat() != MTL::PixelFormatDepth32Float) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth texture target"
        );
    }
    if (texture->textureType() != expectedType) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Depth attachment target does not match the texture shape"
        );
    }
    return texture;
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

    const auto resolve = kc::Overloader{
        [this, &pass](SurfaceDepth) {
            return resolveSurfaceDepth(pass.colorAttachments);
        },
        [this](const DepthTexture2D& flat) {
            return resolveDepthTexture(flat.texture, MTL::TextureType2D);
        },
        [this](const DepthCubeFace& cube) -> Result<MTL::Texture*> {
            if (cube.face > CubeFace::negativeZ) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument, "Invalid depth cube face"
                );
            }
            return resolveDepthTexture(cube.texture, MTL::TextureTypeCube);
        },
    };
    return std::visit(resolve, depth.target);
}

Result<MTL::Texture*> MetalRenderPassRecorder::resolveSurfaceDepth(
    std::span<const ColorAttachment> colorAttachments
) {
    if (colorAttachments.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Surface-backed depth requires a single surface color target"
        );
    }
    const auto* surface =
        std::get_if<SurfaceHandle>(&colorAttachments.front().target);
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

    if (const auto& depthAttachment = description.depthAttachment) {
        const auto depth = resolveDepthTarget(description);
        if (not depth) {
            return Error::unexpected(depth.error());
        }
        auto* attachment = renderPass->depthAttachment();
        attachment->setTexture(*depth);
        if (const auto* cube =
                std::get_if<DepthCubeFace>(&depthAttachment->target)) {
            attachment->setSlice(static_cast<u32>(cube->face));
        }
        attachment->setLoadAction(MTL::LoadActionClear);
        attachment->setStoreAction(toMetal(depthAttachment->storeOp));
        attachment->setClearDepth(depthAttachment->clearDepth);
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

    const auto depthTexture =
        description.depthAttachment.and_then(&DepthAttachment::textureHandle);
    MetalRenderPassEncoder encoder{
        m_resourcePool, nativeEncoder, *renderPass, depthTexture
    };
    if (const auto r = record(encoder); not r) {
        return r;
    }

    for (const auto& attachment : description.colorAttachments) {
        if (const auto* surface =
                std::get_if<SurfaceHandle>(&attachment.target)) {
            const auto acquired = std::ranges::find(
                m_acquiredSurfaces, *surface, &AcquiredSurface::handle
            );
            log::expect(
                acquired != m_acquiredSurfaces.end(),
                "Missing acquired drawable"
            );
            acquired->shouldPresent = attachment.storeOp == StoreOp::store;
        }
    }
    return {};
}

void MetalRenderPassRecorder::schedulePresentations() {
    for (const auto& surface : m_acquiredSurfaces) {
        if (surface.shouldPresent) {
            m_commandBuffer->presentDrawable(surface.drawable);
        }
    }
}

}  // namespace sl
