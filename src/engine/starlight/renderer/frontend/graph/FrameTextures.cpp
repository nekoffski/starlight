#include "FrameTextures.hh"

#include <algorithm>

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
      m_color(color.size()) {
    size_t writes = 0;
    for (size_t i = 0; i < depth.size(); ++i) {
        auto& texture = m_depth[i];
        texture.firstWrite = writes;
        texture.writeCount =
            depth[i].shape == TextureShape::cube ? cubeFaceCount : 1u;
        writes += texture.writeCount;
    }
    for (auto& texture : m_color) {
        texture.firstWrite = writes++;
    }
    // Size the table once so active writes can hold references to its entries.
    m_writes.resize(writes, WriteStatus::unwritten);
}

Result<FrameTextureWrite> FrameTextures::beginDepthWrite(
    FrameDepthId id, u32 part
) {
    auto& texture = m_depth[id.value];
    auto& status = m_writes[texture.firstWrite + part];
    if (status != WriteStatus::unwritten) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Conflicting frame depth output: {}", id.value
        );
    }
    if (not texture.handle) {
        const auto handle = m_recorder.acquireSampledDepthTexture(
            m_depthDescriptions[id.value]
        );
        if (not handle) {
            return Error::unexpected(handle.error());
        }
        texture.handle = *handle;
    }
    status = WriteStatus::attempted;
    return FrameTextureWrite{.texture = *texture.handle, .status = status};
}

Result<FrameTextureWrite> FrameTextures::beginColorWrite(FrameColorId id) {
    auto& texture = m_color[id.value];
    auto& status = m_writes[texture.firstWrite];
    const auto handle =
        m_recorder.acquireSampledColorTexture(m_colorDescriptions[id.value]);
    if (not handle) {
        return Error::unexpected(handle.error());
    }
    texture.handle = *handle;
    status = WriteStatus::attempted;
    return FrameTextureWrite{.texture = *handle, .status = status};
}

Result<TextureHandle> FrameTextures::readDepth(
    FrameDepthId id, Opt<TextureHandle> activeDepth
) const {
    const auto& texture = m_depth[id.value];
    if (not texture.handle) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing frame depth output: {}",
            id.value
        );
    }
    if (activeDepth == *texture.handle) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Render pass samples its own depth attachment"
        );
    }

    const auto writes =
        std::span(m_writes).subspan(texture.firstWrite, texture.writeCount);
    if (std::ranges::any_of(writes, [](WriteStatus status) {
            return status != WriteStatus::stored;
        })) {
        if (texture.writeCount == cubeFaceCount) {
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
    return *texture.handle;
}

Result<TextureHandle> FrameTextures::readColor(FrameColorId id) const {
    const auto& texture = m_color[id.value];
    if (m_writes[texture.firstWrite] != WriteStatus::stored) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Frame color producer was skipped"
        );
    }
    return *texture.handle;
}

bool FrameTextures::containsStoredColor(TextureHandle handle) const {
    return std::ranges::any_of(m_color, [&](const Texture& texture) {
        return texture.handle == handle &&
               m_writes[texture.firstWrite] == WriteStatus::stored;
    });
}

}  // namespace sl
