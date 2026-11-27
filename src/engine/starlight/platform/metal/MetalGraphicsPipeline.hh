#pragma once

#include <kcore/Concepts.hh>
#include <memory>

#include "Metal.hh"
#include "MetalShader.hh"
#include "starlight/core/Core.hh"
#include "starlight/renderer/rhi/GraphicsPipeline.hh"

namespace sl {

Result<NS::SharedPtr<MTL::VertexDescriptor>> createMetalVertexDescriptor(
    const VertexLayout& layout
);

class MetalGraphicsPipeline : public kc::NonCopyable, public kc::NonMovable {
    using Guard = FactoryGuard<MetalGraphicsPipeline>;

   public:
    static Result<std::unique_ptr<MetalGraphicsPipeline>> create(
        MetalContext& ctx, MetalShader& shader,
        const GraphicsPipelineDescription& description
    );

    static Result<NS::SharedPtr<MTL::DepthStencilState>> createDepthState(
        MetalContext& ctx, const DepthState& description,
        Opt<DepthFormat> attachmentFormat
    );

    explicit MetalGraphicsPipeline(
        NS::SharedPtr<MTL::RenderPipelineState> pipelineState,
        NS::SharedPtr<MTL::DepthStencilState> depthState,
        AttachmentFormats attachmentFormats, ShaderHandle shader, Guard
    );
    ~MetalGraphicsPipeline() = default;

    MTL::RenderPipelineState& state();
    MTL::DepthStencilState* depthState() const { return m_depthState.get(); }
    ShaderHandle shader() const { return m_shader; }

    const AttachmentFormats& attachmentFormats() const {
        return m_attachmentFormats;
    }

   private:
    NS::SharedPtr<MTL::RenderPipelineState> m_pipelineState;
    NS::SharedPtr<MTL::DepthStencilState> m_depthState;
    AttachmentFormats m_attachmentFormats;
    ShaderHandle m_shader;
};

}  // namespace sl
