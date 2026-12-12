#pragma once

#include <kcore/Concepts.hh>
#include <kcore/containers/FlatMap.hh>

#include "DrawParameters.hh"
#include "RenderPath.hh"
#include "starlight/renderer/primitives/PrimitivePool.hh"

namespace sl {

class DrawListEncoder : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit DrawListEncoder(RenderDevice& device, PrimitivePool& primitives);

    /// Records a prepared frame in pass order. Draw ranges must be validated
    /// on acceptance because each batch borrows a slice of the frame's items.
    Result<void> encode(RenderPassRecorder& recorder, const FramePlan& frame);

    void destroyPipelinesForShader(ShaderHandle handle);

   private:
    struct DrawInputs {
        DrawParameters::PassInputs pass;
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
    const PrimitivePool& m_primitivePool;
    kc::FlatMap<GraphicsPipelineDescription, GraphicsPipelineHandle>
        m_graphicsPipelines;
};

}  // namespace sl
