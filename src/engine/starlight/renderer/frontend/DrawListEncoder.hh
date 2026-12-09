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

    /// Records a prepared frame in pass order. Draw ranges must be validated
    /// on acceptance because each batch borrows a slice of the frame's items.
    Result<void> encode(RenderPassRecorder& recorder, const FramePlan& frame);

    void destroyPipelinesForShader(ShaderHandle handle);

    static bool usesParameter(
        const ShaderDescription& shader, std::string_view name
    );

    /// Keeps the draw's own blocks and selects pass blocks named in the
    /// shader reflection. Acceptance and encoding share this selection so
    /// they see the same blocks for the draw.
    static std::vector<ShaderParameterBlock> resolveParameters(
        const ShaderDescription& shader, const RenderItem& item,
        std::span<const ShaderParameterBlock> viewParameters
    );

   private:
    struct TextureParameter {
        TextureHandle texture;
        ShaderParameterBlock block;
    };

    struct DrawInputs {
        std::span<const ShaderParameterBlock> viewParameters;
        std::span<const TextureParameter> textureParameters;
        DepthState depth;
    };

    Result<GraphicsPipelineHandle> resolveGraphicsPipeline(
        const GraphicsPipelineDescription& description
    );

    Result<void> encodeItems(
        RenderPassEncoder& encoder, std::span<const RenderItem> items,
        const DrawInputs& inputs
    );

    Result<void> encodeItem(
        RenderPassEncoder& encoder, const RenderItem& item,
        const DrawInputs& inputs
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
