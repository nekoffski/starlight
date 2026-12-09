#pragma once

#include "FramePass.hh"

namespace sl {

/// Checks color dependencies and attachment compatibility from the plan.
/// Call it in pass order so each read can be checked against an earlier
/// writer that declared a store. Recording verifies that the store occurred.
class FrameColorValidation {
   public:
    explicit FrameColorValidation(
        std::span<const ColorTextureDescription> descriptions,
        std::span<const DepthTextureDescription> depthTextures
    );

    /// Validates against earlier declarations in this frame. Success records
    /// this pass's output and store policy for subsequent validation calls.
    Result<void> validatePass(const FramePassDescription& pass);

   private:
    std::span<const ColorTextureDescription> m_descriptions;
    std::span<const DepthTextureDescription> m_depthTextures;
    std::vector<Opt<StoreOp>> m_writes;
};

}  // namespace sl
