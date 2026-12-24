#pragma once

#include "FrameTextureWrites.hh"

namespace sl {

/// Checks attachment declarations in pass order, assuming each declared
/// store succeeds. Recording checks the actual results on the GPU path.
class FrameAttachmentValidator {
   public:
    FrameAttachmentValidator(
        std::span<const ColorTextureDescription> colorTextures,
        std::span<const DepthTextureDescription> depthTextures
    );

    Result<void> validateColor(const FramePassDescription& pass);

    /// Validates depth dependencies and remembers any declared write.
    /// The format is empty for a pass without a depth attachment.
    Result<Opt<DepthFormat>> validateDepth(const FramePassDescription& pass);

   private:
    std::span<const ColorTextureDescription> m_colorTextures;
    std::span<const DepthTextureDescription> m_depthTextures;
    FrameTextureWrites m_writes;
};

}  // namespace sl
