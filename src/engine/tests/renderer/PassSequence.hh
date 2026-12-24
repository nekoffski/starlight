#pragma once

#include "starlight/renderer/frame/graph/FrameAttachmentValidator.hh"
#include "starlight/renderer/frame/graph/FramePassRecorder.hh"

namespace sl::test {

/// Runs standalone passes for readback and dependency tests. These fixtures
/// bypass frame submission, so the sequence checks color declarations before
/// forwarding each pass to the production recorder.
class PassSequence {
   public:
    void addRenderPass(FramePassDescription pass, FramePassCallback encode) {
        m_passes.push_back({std::move(pass), std::move(encode)});
    }

    Result<void> record(
        RenderPassRecorder& recorder,
        std::span<const DepthTextureDescription> depth = {},
        std::span<const ColorTextureDescription> color = {}
    ) const {
        FrameAttachmentValidator attachments{color, depth};
        FramePassRecorder passes{recorder, depth, color};
        for (const auto& pass : m_passes) {
            if (const auto r = attachments.validateColor(pass.description);
                not r) {
                return r;
            }
            if (const auto r = passes.record(pass.description, pass.encode);
                not r) {
                return r;
            }
        }
        return {};
    }

   private:
    struct Pass {
        FramePassDescription description;
        FramePassCallback encode;
    };

    std::vector<Pass> m_passes;
};

}  // namespace sl::test
