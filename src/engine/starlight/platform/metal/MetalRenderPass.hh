#pragma once

#include "Metal.hh"
#include "MetalResourcePool.hh"
#include "starlight/renderer/rhi/RenderPass.hh"

namespace sl {

class MetalRenderPassEncoder : public RenderPassEncoder {
    struct MetalBufferSlice {
        MetalBuffer* buffer{nullptr};
        u32 offset{0};
    };

   public:
    explicit MetalRenderPassEncoder(
        MetalResourcePool& resourcePool, MTL::RenderCommandEncoder* encoder,
        const MTL::RenderPassDescriptor& pass,
        Opt<TextureHandle> depthTexture = {}
    );
    ~MetalRenderPassEncoder() override;

    Result<AttachmentFormats> attachmentFormats() const override {
        return m_attachmentFormats;
    }

    Result<void> setPipeline(GraphicsPipelineHandle pipeline) override;

    Result<void> setVertexBuffer(const DeviceBufferSlice& slice) override;
    Result<void> setIndexBuffer(const DeviceBufferSlice& slice) override;

    Result<void> setShaderParameters(
        const ShaderDescription& shader,
        std::span<const ShaderParameterBlock> parameters,
        const ShaderResourceDependencies& resources
    ) override;

    void draw(u32 vertexCount) override;
    void drawIndexed(const IndexedDrawDescription& draw) override;

   private:
    MetalResourcePool& m_resourcePool;
    MTL::RenderCommandEncoder* m_encoder;
    Opt<MetalBufferSlice> m_indexBuffer;
    Result<AttachmentFormats> m_attachmentFormats;
    Opt<TextureHandle> m_depthTexture;
};

MTL::LoadAction toMetal(LoadOp op);
MTL::StoreAction toMetal(StoreOp op);

}  // namespace sl
