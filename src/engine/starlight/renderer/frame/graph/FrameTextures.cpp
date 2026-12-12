#include "FrameTextures.hh"

namespace sl {

FrameTextures::FrameTextures(
    RenderPassRecorder& recorder,
    std::span<const DepthTextureDescription> depth,
    std::span<const ColorTextureDescription> color
)
    : m_recorder(recorder),
      m_depthDescriptions(depth),
      m_colorDescriptions(color),
      m_depth(depth.size()),
      m_color(color.size()),
      m_writes(depth, color.size()) {}

Result<FrameTextureWrite> FrameTextures::beginDepthWrite(
    FrameDepthSubresource subresource
) {
    const auto index = subresource.id.value;
    auto& texture = m_depth[index];
    auto& status = m_writes.depth(subresource);
    if (status != WriteStatus::unwritten) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Conflicting frame depth output: {}", index
        );
    }
    if (not texture) {
        const auto handle =
            m_recorder.acquireSampledDepthTexture(m_depthDescriptions[index]);
        if (not handle) {
            return Error::unexpected(handle.error());
        }
        texture = *handle;
    }
    status = WriteStatus::attempted;
    return FrameTextureWrite{.texture = *texture, .status = status};
}

Result<FrameTextureWrite> FrameTextures::beginColorWrite(FrameColorId id) {
    auto& status = m_writes.color(id);
    const auto handle =
        m_recorder.acquireSampledColorTexture(m_colorDescriptions[id.value]);
    if (not handle) {
        return Error::unexpected(handle.error());
    }
    m_color[id.value] = *handle;
    status = WriteStatus::attempted;
    return FrameTextureWrite{.texture = *handle, .status = status};
}

Result<TextureHandle> FrameTextures::readDepth(
    FrameDepthId id, Opt<TextureHandle> activeDepth
) const {
    const auto& texture = m_depth[id.value];
    if (not texture) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing frame depth output: {}",
            id.value
        );
    }
    if (activeDepth == *texture) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Render pass samples its own depth attachment"
        );
    }

    if (not m_writes.depthStored(id)) {
        if (m_depthDescriptions[id.value].shape == TextureShape::cube) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame depth cube requires six stored faces: {}", id.value
            );
        }
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Sampled depth requires an earlier pass that stored it"
        );
    }
    return *texture;
}

Result<TextureHandle> FrameTextures::readColor(FrameColorId id) const {
    if (m_writes.color(id) != WriteStatus::stored) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Frame color producer was skipped"
        );
    }
    return *m_color[id.value];
}

}  // namespace sl
