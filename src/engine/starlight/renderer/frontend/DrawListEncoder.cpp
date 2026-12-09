#include "DrawListEncoder.hh"

#include <algorithm>
#include <kcore/Pipeline.hh>

#include "FrameTextureParameters.hh"
#include "graph/FramePassRecorder.hh"

namespace sl {

DrawListEncoder::DrawListEncoder(
    RenderDevice& device, RendererResourcePool& resources
)
    : m_device(device), m_resourcePool(resources) {}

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
    const auto items = std::span(frame.items);
    std::vector<TextureParameter> textureParameters;
    for (const auto& pass : frame.passes) {
        const auto batches = std::span(pass.batches);
        const auto parameters = std::span(pass.parameters);
        auto recordPass =
            [this, items, batches, parameters, &textureParameters](
                RenderPassEncoder& encoder,
                std::span<const FrameTextureBinding> textureBindings
            ) -> Result<void> {
            textureParameters.clear();
            textureParameters.reserve(textureBindings.size());
            for (const auto& binding : textureBindings) {
                textureParameters.push_back(
                    {binding.texture, textureParameter(binding)}
                );
            }
            for (const auto& batch : batches) {
                const auto draws =
                    items.subspan(batch.firstItem, batch.itemCount);
                const DrawInputs inputs{
                    .viewParameters = parameters,
                    .textureParameters = textureParameters,
                    .depth = batch.depth,
                };
                const auto r = encodeItems(encoder, draws, inputs);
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

bool DrawListEncoder::usesParameter(
    const ShaderDescription& shader, std::string_view name
) {
    return std::ranges::contains(shader.uniforms, name, &ShaderUniform::name);
}

std::vector<ShaderParameterBlock> DrawListEncoder::resolveParameters(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const ShaderParameterBlock> viewParameters
) {
    std::vector<ShaderParameterBlock> blocks;
    blocks.reserve(item.parameters.size() + viewParameters.size());
    blocks.insert(blocks.end(), item.parameters.begin(), item.parameters.end());
    for (const auto& block : viewParameters) {
        if (usesParameter(shader, block.name)) {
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
    const DrawInputs& inputs
) {
    for (const auto& item : items) {
        const auto r = encodeItem(encoder, item, inputs);
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> DrawListEncoder::encodeItem(
    RenderPassEncoder& encoder, const RenderItem& item, const DrawInputs& inputs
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

    auto parameters = resolveParameters(*shader, item, inputs.viewParameters);
    Opt<ShaderResourceDependencies> sampledFrameResources;
    for (const auto& parameter : inputs.textureParameters) {
        if (not usesParameter(*shader, parameter.block.name)) {
            continue;
        }
        parameters.push_back(parameter.block);
        if (not sampledFrameResources) {
            sampledFrameResources = item.sampledResources;
        }
        if (not std::ranges::contains(
                sampledFrameResources->textures, parameter.texture
            )) {
            sampledFrameResources->textures.push_back(parameter.texture);
        }
    }
    const auto& dependencies =
        sampledFrameResources ? *sampledFrameResources : item.sampledResources;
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
            r = encoder.setShaderParameters(parameters, dependencies);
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
