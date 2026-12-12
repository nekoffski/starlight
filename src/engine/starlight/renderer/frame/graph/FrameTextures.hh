#pragma once

#include <kcore/Concepts.hh>

#include "FrameTextureWrites.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

/// Carries the acquired handle and the exact subresource reserved by this pass.
/// Its status reference belongs to the frame's texture table, so completion
/// can publish the store without resolving the attachment again.
struct FrameTextureWrite {
    TextureHandle texture;
    WriteStatus& status;

    /// Publish this subresource after a successful pass with `StoreOp::store`.
    void store() const { status = WriteStatus::stored; }
};

/// Maps frame texture IDs to acquired handles and tracks what was written in
/// this recording. The backend owns the allocations through GPU completion.
/// One status per writable subresource keeps 2D and cube tracking in one table.
class FrameTextures : public kc::NonCopyable, public kc::NonMovable {
   public:
    FrameTextures(
        RenderPassRecorder& recorder,
        std::span<const DepthTextureDescription> depth,
        std::span<const ColorTextureDescription> color
    );

    /// Reserves the whole 2D texture at part zero or the selected cube face.
    /// The caller validates the ID and part first. A duplicate attempt fails
    /// even if the earlier writer skipped or discarded its result.
    Result<FrameTextureWrite> beginDepthWrite(
        FrameDepthSubresource subresource
    );

    /// Acquires the attachment for a color writer. The caller validates that
    /// the ID is in range and has a single declared writer.
    Result<FrameTextureWrite> beginColorWrite(FrameColorId id);

    /// Sampling a validated ID requires a store of the whole 2D texture or
    /// all six cube faces. The active handle detects feedback even when the
    /// pass writes just one face of the sampled cube.
    Result<TextureHandle> readDepth(
        FrameDepthId id, Opt<TextureHandle> activeDepth
    ) const;

    /// Takes a validated ID and returns its handle after a successful store.
    Result<TextureHandle> readColor(FrameColorId id) const;

   private:
    RenderPassRecorder& m_recorder;
    std::span<const DepthTextureDescription> m_depthDescriptions;
    std::span<const ColorTextureDescription> m_colorDescriptions;
    std::vector<Opt<TextureHandle>> m_depth;
    std::vector<Opt<TextureHandle>> m_color;
    FrameTextureWrites m_writes;
};

}  // namespace sl
