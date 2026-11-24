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
        MetalContext& ctx, const DepthState& description
    );

    explicit MetalGraphicsPipeline(
        NS::SharedPtr<MTL::RenderPipelineState> pipelineState,
        NS::SharedPtr<MTL::DepthStencilState> depthState,
        bool hasColorAttachment, DepthState depthDescription, Guard
    );
    ~MetalGraphicsPipeline() = default;

    MTL::RenderPipelineState& state();
    MTL::DepthStencilState* depthState() const { return m_depthState.get(); }

    Result<void> validateAttachments(
        size_t colorCount, Opt<DepthFormat> format
    ) const {
        if (colorCount != (m_hasColorAttachment ? 1u : 0u)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Pipeline color targets do not match the pass"
            );
        }
        return m_depthDescription.validateAttachment(format);
    }

   private:
    NS::SharedPtr<MTL::RenderPipelineState> m_pipelineState;
    NS::SharedPtr<MTL::DepthStencilState> m_depthState;
    bool m_hasColorAttachment;
    DepthState m_depthDescription;
};

}  // namespace sl
