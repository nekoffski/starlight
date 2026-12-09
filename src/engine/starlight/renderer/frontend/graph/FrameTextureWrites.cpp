#include "FrameTextureWrites.hh"

#include <algorithm>

namespace sl {

FrameTextureWrites::FrameTextureWrites(
    std::span<const DepthTextureDescription> depth, size_t colorCount
) {
    m_depth.reserve(depth.size());
    for (const auto& texture : depth) {
        const auto count =
            texture.shape == TextureShape::cube ? cubeFaceCount : 1u;
        m_depth.push_back({.first = m_colorStart, .count = count});
        m_colorStart += count;
    }
    // Recording keeps references to individual entries until each pass
    // finishes.
    m_writes.resize(m_colorStart + colorCount, WriteStatus::unwritten);
}

WriteStatus& FrameTextureWrites::depth(FrameDepthSubresource subresource) {
    return m_writes[m_depth[subresource.id.value].first + subresource.index];
}

bool FrameTextureWrites::depthStored(FrameDepthId id) const {
    const auto& range = m_depth[id.value];
    return std::ranges::all_of(
        std::span(m_writes).subspan(range.first, range.count),
        [](WriteStatus status) { return status == WriteStatus::stored; }
    );
}

WriteStatus& FrameTextureWrites::color(FrameColorId id) {
    return m_writes[m_colorStart + id.value];
}

WriteStatus FrameTextureWrites::color(FrameColorId id) const {
    return m_writes[m_colorStart + id.value];
}

}  // namespace sl
