#pragma once

#include "starlight/platform/metal/MetalRenderPass.hh"
#include "starlight/platform/metal/MetalRenderPassRecorder.hh"

namespace sl::test {

class ReadbackPassRecorder : public RenderPassRecorder {
   public:
    explicit ReadbackPassRecorder(
        MetalRenderPassRecorder& recorder, MetalResourcePool& resources,
        MTL::CommandBuffer& commands, MTL::RenderPassDescriptor& outputPass
    )
        : m_recorder(recorder),
          m_resources(resources),
          m_commands(commands),
          m_outputPass(outputPass) {}

    Result<TextureHandle> acquireSampledDepthTexture(
        const DepthTextureDescription& description
    ) override {
        return m_recorder.acquireSampledDepthTexture(description);
    }

    Result<TextureHandle> acquireSampledColorTexture(
        const ColorTextureDescription& description
    ) override {
        return m_recorder.acquireSampledColorTexture(description);
    }

    Result<Vec2u> acquireDrawableSize(SurfaceHandle surface) override {
        return m_recorder.acquireDrawableSize(surface);
    }

    Result<void> renderPass(
        const RenderPassDescription& pass, const RenderPassCallback& record
    ) override {
        const bool writesSurface = pass.colorAttachments.size() == 1 &&
                                   std::holds_alternative<SurfaceHandle>(
                                       pass.colorAttachments.front().target
                                   );
        if (not writesSurface) {
            return m_recorder.renderPass(pass, record);
        }

        auto* native = m_commands.renderCommandEncoder(&m_outputPass);
        if (not native) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Failed to open the readback pass"
            );
        }
        MetalRenderPassEncoder encoder{m_resources, native, m_outputPass};
        return record(encoder);
    }

   private:
    MetalRenderPassRecorder& m_recorder;
    MetalResourcePool& m_resources;
    MTL::CommandBuffer& m_commands;
    MTL::RenderPassDescriptor& m_outputPass;
};

}  // namespace sl::test
