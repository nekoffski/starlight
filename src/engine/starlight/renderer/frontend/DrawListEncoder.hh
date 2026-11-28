#pragma once

#include <kcore/Concepts.hh>
#include <kcore/containers/FlatMap.hh>

#include "RenderPath.hh"
#include "RendererResourcePool.hh"

namespace sl {

class DrawListEncoder : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit DrawListEncoder(
        RenderDevice& device, RendererResourcePool& resources
    );

    // The renderer validates pass ranges before queueing the frame.
    Result<void> encode(
        RenderPassRecorder& recorder, const PreparedFrame& frame
    );

    void destroyPipelinesForShader(ShaderHandle handle);

    static std::vector<ShaderParameterBlock> resolveParameters(
        const ShaderDescription& shader, const RenderItem& item,
        std::span<const ShaderParameterBlock> viewParameters
    );

   private:
    Result<GraphicsPipelineHandle> resolveGraphicsPipeline(
        const GraphicsPipelineDescription& description
    );

    Result<void> encodeItems(
        RenderPassEncoder& encoder, std::span<const RenderItem> items,
        std::span<const ShaderParameterBlock> viewParameters, DepthState depth
    );

    Result<void> encodeItem(
        RenderPassEncoder& encoder, const RenderItem& item,
        std::span<const ShaderParameterBlock> viewParameters, DepthState depth
    );

    static Result<void> encodePrimitive(
        RenderPassEncoder& encoder, const Primitive& primitive,
        const Opt<IndexRange>& indexRange
    );

    RenderDevice& m_device;
    RendererResourcePool& m_resourcePool;
    kc::FlatMap<GraphicsPipelineDescription, GraphicsPipelineHandle>
        m_graphicsPipelines;
};

}  // namespace sl
