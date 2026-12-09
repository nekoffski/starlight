#pragma once

#include "FramePass.hh"

namespace sl {

enum class WriteStatus : u8 { unwritten, attempted, stored };

/// Tracks one status per writable texture subresource. Acceptance uses the
/// declared writes, while recording uses successful stores from the backend.
/// Callers validate IDs and subresource indices against the frame's texture
/// descriptions before accessing the table.
class FrameTextureWrites {
   public:
    FrameTextureWrites(
        std::span<const DepthTextureDescription> depth, size_t colorCount
    );

    WriteStatus& depth(FrameDepthSubresource subresource);
    bool depthStored(FrameDepthId id) const;
    WriteStatus& color(FrameColorId id);
    WriteStatus color(FrameColorId id) const;

   private:
    struct DepthRange {
        size_t first;
        size_t count;
    };

    std::vector<DepthRange> m_depth;
    size_t m_colorStart{0};
    std::vector<WriteStatus> m_writes;
};

}  // namespace sl
