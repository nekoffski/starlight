#include "DrawListEncoder.hh"

#include <algorithm>
#include <kcore/Pipeline.hh>

#include "RenderGraph.hh"

namespace sl {

DrawListEncoder::DrawListEncoder(
    RenderDevice& device, RendererResourcePool& resources
)
    : m_device(device), m_resourcePool(resources) {}

Result<void> DrawListEncoder::encode(
    RenderPassRecorder& recorder, const PreparedFrame& frame
) {
    RenderGraph graph;
    for (const auto& pass : frame.passes) {
        const RenderPassDescription description{
            .label = pass.label,
            .colorAttachments = pass.colorAttachments,
            .depthAttachment = pass.depthAttachment,
        };
        const auto items =
            std::span(frame.items).subspan(pass.firstItem, pass.itemCount);
        const auto parameters = std::span(pass.parameters);
        auto recordPass = [this, items, parameters,
                           depth = pass.depth](RenderPassEncoder& encoder) {
            return encodeItems(encoder, items, parameters, depth);
        };
        graph.addRenderPass(description, std::move(recordPass));
    }

    return graph.record(recorder);
}

void DrawListEncoder::destroyPipelinesForShader(ShaderHandle handle) {
    // Finish fallible bookkeeping before destroying any cached pipeline.
    std::vector<GraphicsPipelineDescription> expired;
    m_graphicsPipelines.forEach([&](const auto& description, auto) {
        if (description.shader == handle) {
            expired.push_back(description);
        }
    });
    for (const auto& description : expired) {
        const auto* pipeline = m_graphicsPipelines.find(description);
        m_device.destroyGraphicsPipeline(*pipeline);
    }
    m_graphicsPipelines.remove(expired);
}

std::vector<ShaderParameterBlock> DrawListEncoder::resolveParameters(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const ShaderParameterBlock> viewParameters
) {
    std::vector<ShaderParameterBlock> blocks;
    blocks.reserve(item.parameters.size() + viewParameters.size());
    blocks.insert(blocks.end(), item.parameters.begin(), item.parameters.end());
    for (const auto& block : viewParameters) {
        const bool usesBlock = std::ranges::contains(
            shader.uniforms, block.name, &ShaderUniform::name
        );
        if (usesBlock) {
            blocks.push_back(block);
        }
    }
    return blocks;
}

Result<GraphicsPipelineHandle> DrawListEncoder::resolveGraphicsPipeline(
    const GraphicsPipelineDescription& description
) {
    if (auto pipeline = m_graphicsPipelines.find(description); pipeline) {
        return *pipeline;
    }

    auto pipeline = m_device.createGraphicsPipeline(description);
    if (not pipeline) {
        return Error::unexpected(pipeline.error());
    }
    try {
        return m_graphicsPipelines.emplace(description, *pipeline);
    } catch (...) {
        m_device.destroyGraphicsPipeline(*pipeline);
        throw;
    }
}

Result<void> DrawListEncoder::encodeItems(
    RenderPassEncoder& encoder, std::span<const RenderItem> items,
    std::span<const ShaderParameterBlock> viewParameters, DepthState depth
) {
    for (const auto& item : items) {
        const auto r = encodeItem(encoder, item, viewParameters, depth);
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> DrawListEncoder::encodeItem(
    RenderPassEncoder& encoder, const RenderItem& item,
    std::span<const ShaderParameterBlock> viewParameters, DepthState depth
) {
    if (item.primitives.empty()) {
        return {};
    }

    const auto* shader = m_device.getShaderDescription(item.shader);
    if (not shader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shader handle"
        );
    }

    const auto formats = encoder.attachmentFormats();
    if (not formats) {
        return Error::unexpected(formats.error());
    }

    const auto parameters = resolveParameters(*shader, item, viewParameters);
    bool parametersBound = false;

    for (const auto& draw : item.primitives) {
        const auto* primitive = m_resourcePool.getPrimitive(draw.primitive);
        if (not primitive) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid primitive handle"
            );
        }

        const auto pipeline = resolveGraphicsPipeline({
            .attachmentFormats = *formats,
            .shader = item.shader,
            .vertexLayout = primitive->vertexLayout,
            .depth = depth,
        });
        if (not pipeline) {
            return Error::unexpected(pipeline.error());
        }
        auto r = encoder.setPipeline(*pipeline);
        if (not r) {
            return r;
        }

        if (not parametersBound) {
            r = encoder.setShaderParameters(parameters, item.sampledResources);
            if (not r) {
                return r;
            }
            parametersBound = true;
        }

        r = encodePrimitive(encoder, *primitive, draw.indexRange);
        if (not r) {
            return r;
        }
    }

    return {};
}

Result<void> DrawListEncoder::encodePrimitive(
    RenderPassEncoder& encoder, const Primitive& primitive,
    const Opt<IndexRange>& indexRange
) {
    const auto bindVertexBuffer = [&] {
        return encoder.setVertexBuffer({
            .handle = primitive.vertexBuffer,
            .offset = primitive.vertexBufferOffset,
        });
    };
    const auto bindIndexBuffer = [&] {
        return encoder.setIndexBuffer({
            .handle = primitive.indexBuffer,
            .offset = primitive.indexBufferOffset,
        });
    };

    const auto resolveIndices = [&] {
        return primitive.resolveIndexRange(indexRange);
    };
    const auto drawIndices = [&](const IndexRange& indices) {
        return encoder.drawIndexed({
            .indexCount = indices.indexCount,
            .firstIndex = indices.firstIndex,
        });
    };

    return kc::startPipeline(bindVertexBuffer)
        .then(bindIndexBuffer)
        .then(resolveIndices)
        .then(drawIndices)
        .result();
}

}  // namespace sl
