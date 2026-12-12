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

    /// Records an accepted frame in pass order.
    Result<void> encode(RenderPassRecorder& recorder, const FramePlan& frame);

    void destroyPipelinesForShader(ShaderHandle handle);

   private:
    struct DrawInputs {
        DrawParameters::PassInputs pass;
        DepthState depth;
    };

    Result<GraphicsPipelineHandle> getOrCreatePipeline(
        const GraphicsPipelineDescription& description
    );

    Result<void> encodeGroups(
        RenderPassEncoder& encoder, std::span<const DrawGroup> groups,
        const DrawInputs& inputs
    );

    Result<void> encodeGroup(
        RenderPassEncoder& encoder, const DrawGroup& group,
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
