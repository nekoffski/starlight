#pragma once

#include "FrameTextureBinding.hh"
#include "FrameTextures.hh"

namespace sl {

using FramePassCallback = kc::MoveOnlyFunction<
    Result<void>(RenderPassEncoder&, std::span<const FrameTextureBinding>)>;

/// Records one accepted frame using a single backend recorder. The caller
/// supplies passes in plan order so successful stores are visible to later
/// reads. The texture descriptions must outlive the recorder.
class FramePassRecorder : public kc::NonCopyable, public kc::NonMovable {
   public:
    FramePassRecorder(
        RenderPassRecorder& recorder,
        std::span<const DepthTextureDescription> depth,
        std::span<const ColorTextureDescription> color
    );

    /// Takes a pass with validated color declarations. The synchronous
    /// encoder borrows its bindings for the call, depth first and then color.
    /// A skipped pass returns success and leaves its outputs unavailable.
    Result<void> record(
        const FramePassDescription& pass, const FramePassCallback& encode
    );

   private:
    RenderPassRecorder& m_recorder;
    std::span<const DepthTextureDescription> m_depth;
    FrameTextures m_textures;
    std::vector<ColorAttachment> m_colorAttachments;
    std::vector<FrameTextureBinding> m_bindings;
};

}  // namespace sl
