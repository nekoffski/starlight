#include "DrawListEncoder.hh"

#include <kcore/Pipeline.hh>

#include "graph/FramePassRecorder.hh"

namespace sl {

DrawListEncoder::DrawListEncoder(
    RenderDevice& device, PrimitivePool& primitives
)
    : m_device(device), m_primitivePool(primitives) {}

Result<void> DrawListEncoder::encode(
    RenderPassRecorder& recorder, const FramePlan& frame
) {
    if (const auto& drawable = frame.requiredDrawable) {
        const auto size = recorder.acquireDrawableSize(drawable->surface);
        if (not size) {
            if (size.error().code() == ErrorCode::renderSurfaceNotDrawable) {
                return {};
            }
            return Error::unexpected(size.error());
        }
        if (*size != drawable->size) {
            return {};
        }
    }

    FramePassRecorder passes{
        recorder, frame.depthTextures, frame.colorTextures
    };
    for (const auto& pass : frame.passes) {
        const auto recordPass =
            [this, &pass](
                RenderPassEncoder& encoder,
                std::span<const FrameTextureBinding> textures
            ) -> Result<void> {
            for (const auto& list : pass.drawLists) {
                const DrawInputs inputs{
                    .pass =
                        {.parameters = pass.parameters, .textures = textures},
                    .depth = list.depth,
                };
                const auto r =
                    encodeGroups(encoder, list.draws->groups, inputs);
                if (not r) {
                    return r;
                }
            }
            return {};
        };
        if (const auto r = passes.record(pass.description, recordPass); not r) {
            return r;
        }
    }
    return {};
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

Result<GraphicsPipelineHandle> DrawListEncoder::getOrCreatePipeline(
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

Result<void> DrawListEncoder::encodeGroups(
    RenderPassEncoder& encoder, std::span<const DrawGroup> groups,
    const DrawInputs& inputs
) {
    for (const auto& group : groups) {
        const auto r = encodeGroup(encoder, group, inputs);
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> DrawListEncoder::encodeGroup(
    RenderPassEncoder& encoder, const DrawGroup& group, const DrawInputs& inputs
) {
    if (group.primitives.empty()) {
        return {};
    }

    const auto* shader = m_device.getShaderDescription(group.shader);
    if (not shader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shader handle"
        );
    }

    const auto formats = encoder.attachmentFormats();
    if (not formats) {
        return Error::unexpected(formats.error());
    }

    bool parametersBound = false;

    for (const auto& draw : group.primitives) {
        const auto* primitive = m_primitivePool.getPrimitive(draw.primitive);
        if (not primitive) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid primitive handle"
            );
        }

        const auto pipeline = getOrCreatePipeline({
            .attachmentFormats = *formats,
            .shader = group.shader,
            .vertexLayout = primitive->vertexLayout,
            .depth = inputs.depth,
        });
        if (not pipeline) {
            return Error::unexpected(pipeline.error());
        }
        auto r = encoder.setPipeline(*pipeline);
        if (not r) {
            return r;
        }

        if (not parametersBound) {
            r = DrawParameters::bind(encoder, *shader, group, inputs.pass);
            if (not r) {
                return r;
            }
            parametersBound = true;
        }

        const auto indices =
            draw.indexRange ? primitive->resolveIndexRange(*draw.indexRange)
                            : primitive->resolveIndexRange();
        if (not indices) {
            return Error::unexpected(indices.error());
        }
        r = encodePrimitive(encoder, *primitive, *indices);
        if (not r) {
            return r;
        }
    }

    return {};
}

Result<void> DrawListEncoder::encodePrimitive(
    RenderPassEncoder& encoder, const Primitive& primitive, IndexRange indices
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

    const auto drawIndices = [&] {
        return encoder.drawIndexed({
            .indexCount = indices.indexCount,
            .firstIndex = indices.firstIndex,
            .topology = primitive.topology,
        });
    };

    return kc::startPipeline(bindVertexBuffer)
        .then(bindIndexBuffer)
        .then(drawIndices)
        .result();
}

}  // namespace sl
