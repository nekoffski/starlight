#include "FramePassRecorder.hh"

namespace sl {
namespace {

/// Pairs a backend attachment with the frame texture write it reserves.
/// Window depth has no entry in the frame texture table, so its write is empty.
struct DepthAttachmentWrite {
    DepthAttachment attachment;
    Opt<FrameTextureWrite> write;
};

Result<DepthAttachmentWrite> resolveDepth(
    const PassDepth& depth,
    std::span<const DepthTextureDescription> descriptions,
    FrameTextures& textures
) {
    const auto format = depth.checkedFormat(descriptions);
    if (not format) {
        return Error::unexpected(format.error());
    }
    DepthAttachment attachment{
        .format = *format,
        .clearDepth = depth.clearDepth,
        .storeOp = depth.storeOp,
    };
    const auto subresource = depth.frameSubresource();
    if (not subresource) {
        return DepthAttachmentWrite{.attachment = attachment};
    }
    const auto* cube = std::get_if<CubeFaceDepth>(&depth.target);
    const auto write = textures.beginDepthWrite(*subresource);
    if (not write) {
        return Error::unexpected(write.error());
    }
    if (cube) {
        attachment.target = DepthCubeFace{write->texture, cube->face};
    } else {
        attachment.target = DepthTexture2D{write->texture};
    }
    return DepthAttachmentWrite{.attachment = attachment, .write = *write};
}

}  // namespace

FramePassRecorder::FramePassRecorder(
    RenderPassRecorder& recorder,
    std::span<const DepthTextureDescription> depth,
    std::span<const ColorTextureDescription> color
)
    : m_recorder(recorder),
      m_depth(depth),
      m_textures(recorder, depth, color) {}

Result<void> FramePassRecorder::record(
    const FramePassDescription& pass, const FramePassCallback& encode
) {
    m_bindings.resize(
        pass.frameDepthReads.size() + pass.frameColorReads.size()
    );
    // Check color inputs before acquiring outputs so a skipped producer fails
    // without allocating more textures. Leave the leading slots for depth.
    size_t binding = pass.frameDepthReads.size();
    for (const auto& read : pass.frameColorReads) {
        const auto texture = m_textures.readColor(read.id);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        m_bindings[binding++] = {
            *texture, read.parameterName, ColorTextureIndex{}
        };
    }

    m_colorAttachments.clear();
    m_colorAttachments.reserve(pass.colorAttachments.size());
    Opt<FrameTextureWrite> colorWrite;
    for (const auto& color : pass.colorAttachments) {
        RenderTarget target;
        if (const auto* id = std::get_if<FrameColorId>(&color.target)) {
            const auto write = m_textures.beginColorWrite(*id);
            if (not write) {
                return Error::unexpected(write.error());
            }
            target = write->texture;
            if (color.storeOp == StoreOp::store) {
                colorWrite.emplace(*write);
            }
        } else {
            target = std::get<SurfaceHandle>(color.target);
        }
        m_colorAttachments.push_back({
            .target = target,
            .loadOp = color.loadOp,
            .storeOp = color.storeOp,
            .clearColor = color.clearColor,
        });
    }

    RenderPassDescription description{
        .label = pass.label, .colorAttachments = m_colorAttachments
    };
    Opt<FrameTextureWrite> depthWrite;
    if (const auto& depth = pass.depthAttachment) {
        const auto resolved = resolveDepth(*depth, m_depth, m_textures);
        if (not resolved) {
            return Error::unexpected(resolved.error());
        }
        description.depthAttachment = resolved->attachment;
        if (resolved->write && depth->storeOp == StoreOp::store) {
            depthWrite.emplace(*resolved->write);
        }
    }
    // Depth reads need the resolved output handle to reject feedback.
    const auto activeDepth =
        description.depthAttachment.and_then(&DepthAttachment::textureHandle);
    binding = 0;
    for (const auto& read : pass.frameDepthReads) {
        if (const auto r = read.validate(m_depth); not r) {
            return r;
        }
        const auto texture = m_textures.readDepth(read.id, activeDepth);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        m_bindings[binding++] = {
            *texture, read.parameterName,
            std::visit(
                [](auto dest) -> TextureDestination { return dest; },
                read.destination
            )
        };
    }

    const auto r =
        m_recorder.renderPass(description, [&](RenderPassEncoder& encoder) {
            return encode(encoder, m_bindings);
        });
    if (not r) {
        if (pass.unavailableSurface == UnavailableSurfacePolicy::skipPass &&
            r.error().code() == ErrorCode::renderSurfaceNotDrawable) {
            return {};
        }
        return r;
    }
    if (colorWrite) {
        colorWrite->store();
    }
    if (depthWrite) {
        depthWrite->store();
    }
    return {};
}

}  // namespace sl
