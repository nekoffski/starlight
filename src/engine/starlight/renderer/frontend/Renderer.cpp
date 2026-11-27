#include "Renderer.hh"

#include <algorithm>
#include <kcore/Functional.hh>
#include <kcore/Pipeline.hh>
#include <string_view>
#include <unordered_set>

#include "RenderGraph.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {
namespace {

Result<void> validateViewParameterNames(
    std::span<const ShaderParameterBlock> parameters
) {
    std::unordered_set<std::string_view> names;
    names.reserve(parameters.size());
    for (const auto& block : parameters) {
        if (not names.insert(block.name).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate view parameter block: {}", block.name
            );
        }
    }
    return {};
}

std::vector<ShaderParameterBlock> resolveItemParameters(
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

Result<void> validateItemParameters(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const RenderView> views
) {
    if (views.empty()) {
        return ShaderParameterValidator::validateAll(
            shader.uniforms, item.parameters
        );
    }
    for (const auto& view : views) {
        const auto blocks =
            resolveItemParameters(shader, item, view.parameters);
        const auto r =
            ShaderParameterValidator::validateAll(shader.uniforms, blocks);
        if (not r) {
            return r;
        }
    }
    return {};
}

}  // namespace

Renderer::Renderer(const Config& config, RenderDevice& device)
    : m_config(config), m_device(device), m_resourcePool(config, device) {}

bool Renderer::tick() {
    if (m_pendingRequests.empty()) {
        return false;
    }
    tryToSubmitFrame();
    return true;
}

void Renderer::flush() {
    for (;;) {
        if (not tick()) {
            break;
        }
    }
}

Result<void> Renderer::submit(const RenderRequest& request) {
    const auto r = validateRequest(request);
    if (not r) {
        return r;
    }
    m_pendingRequests.push(request);
    return {};
}

Result<void> Renderer::validateRequest(const RenderRequest& request) {
    if (m_pendingRequests.size() >= m_config.renderer.maxFramesInFlight) {
        return Error::unexpected(
            ErrorCode::tooManyFrameRequests, "Too many frame requests"
        );
    }
    for (const auto& view : request.views) {
        if (not m_device.hasSurface(view.target)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid view surface"
            );
        }
        const auto r = validateViewParameterNames(view.parameters);
        if (not r) {
            return r;
        }
    }
    const auto r = m_device.validateResources(request.resources);
    if (not r) {
        return r;
    }
    for (const auto& item : request.scene.items) {
        if (not request.resources.containsAll(item.sampledResources)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Draw samples resources missing from the frame dependencies"
            );
        }
        const auto* shader = m_device.getShaderDescription(item.shader);
        if (not shader) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid shader dependency"
            );
        }
        const auto r = validateItemParameters(*shader, item, request.views);
        if (not r) {
            return r;
        }
        for (const auto& draw : item.primitives) {
            const auto* geometry = m_resourcePool.getPrimitive(draw.primitive);
            if (not geometry) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Invalid primitive dependency"
                );
            }
            const auto indices = geometry->resolveIndexRange(draw.indexRange);
            if (not indices) {
                return Error::unexpected(indices.error());
            }
            if (not shader->vertexInputs) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Shader does not declare vertex inputs"
                );
            }
            const auto r = validateVertexCompatibility(
                geometry->vertexLayout, *shader->vertexInputs
            );
            if (not r) {
                return r;
            }
        }
    }
    return {};
}

Result<ShaderHandle> Renderer::createShader(
    const ShaderDescription& description
) {
    const auto r = description.validateParameterNames();
    if (not r) {
        return Error::unexpected(r.error());
    }
    return m_device.createShader(description);
}

Result<SurfaceHandle> Renderer::createTarget(
    std::shared_ptr<RenderSurfaceProvider> surfaceProvider
) {
    auto surface = m_device.attachSurface(std::move(surfaceProvider));

    if (not surface) {
        return Error::unexpected(
            ErrorCode::surfaceCreationFailed,
            "Failed to create render surface: {}", surface.error()
        );
    }
    return *surface;
}

void Renderer::destroyTarget(SurfaceHandle target) {
    if (not m_device.hasSurface(target)) {
        return;
    }
    flush();
    m_device.waitIdle();
    m_device.destroySurface(target);
}

// shortcut: GPU-idle release stalls; defer retirement when resources churn.
void Renderer::destroyTexture(TextureHandle handle) {
    flush();
    m_device.waitIdle();
    m_device.destroyTexture(handle);
}

void Renderer::destroySampler(SamplerHandle handle) {
    flush();
    m_device.waitIdle();
    m_device.destroySampler(handle);
}

void Renderer::destroyPrimitive(PrimitiveHandle handle) {
    if (not m_resourcePool.getPrimitive(handle)) {
        return;
    }
    flush();
    m_device.waitIdle();
    m_resourcePool.destroyPrimitive(handle);
}

void Renderer::destroyShader(ShaderHandle handle) {
    flush();
    m_device.waitIdle();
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
    m_device.destroyShader(handle);
}

void Renderer::tryToSubmitFrame() {
    const auto& request = m_pendingRequests.front();
    KCORE_NAMED_DEFER(requestDropper) { m_pendingRequests.pop(); };

    const auto r = m_device.trySubmitFrame([&](RenderFrameRecorder& context) {
        return recordFrame(context, request);
    });

    if (not r) [[unlikely]] {
        if (r.error().code() != ErrorCode::tooManyFramesInFlight) [[likely]] {
            log::error("Failed to record frame: {}", r.error());
        } else {
            requestDropper.dismiss();
        }
        return;
    }
}

Result<GraphicsPipelineHandle> Renderer::resolveGraphicsPipeline(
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

Result<void> Renderer::recordFrame(
    RenderFrameRecorder& recorder, const RenderRequest& request
) {
    RenderGraph graph;
    constexpr PassConfiguration opaquePass{
        .depthAttachment = DepthAttachment{},
        .depthCompare = DepthCompare::less,
        .depthWrite = true,
    };

    for (const auto& view : request.views) {
        ColorAttachment attachment{
            .target = view.target,
            .loadOp = LoadOp::clear,
            .storeOp = StoreOp::store,
            .clearColor = request.clearColor
        };

        RenderPassDescription pass{
            .label = "Opaque Pass",
            .colorAttachments = std::span(&attachment, 1),
            .depthAttachment = opaquePass.depthAttachment
        };

        auto recordPass = [this, &request, parameters = view.parameters,
                           opaquePass](RenderPassEncoder& encoder) {
            return recordView(encoder, request, parameters, opaquePass);
        };
        graph.addRenderPass(pass, std::move(recordPass));
    }

    return graph.record(recorder);
}

Result<void> Renderer::recordView(
    RenderPassEncoder& encoder, const RenderRequest& request,
    std::span<const ShaderParameterBlock> viewParameters,
    const PassConfiguration& pass
) {
    for (const auto& item : request.scene.items) {
        const auto r = recordItem(encoder, item, viewParameters, pass);
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> Renderer::recordItem(
    RenderPassEncoder& encoder, const RenderItem& item,
    std::span<const ShaderParameterBlock> viewParameters,
    const PassConfiguration& pass
) {
    const auto* shader = m_device.getShaderDescription(item.shader);
    if (not shader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shader handle"
        );
    }
    const auto parameters =
        resolveItemParameters(*shader, item, viewParameters);
    const auto r =
        encoder.setShaderParameters(*shader, parameters, item.sampledResources);
    if (not r) {
        return r;
    }
    for (const auto& draw : item.primitives) {
        const auto r = recordPrimitive(encoder, item.shader, draw, pass);
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> Renderer::recordPrimitive(
    RenderPassEncoder& encoder, ShaderHandle shader, const PrimitiveDraw& draw,
    const PassConfiguration& pass
) {
    const auto* primitive = m_resourcePool.getPrimitive(draw.primitive);
    if (not primitive) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid primitive handle"
        );
    }
    Opt<DepthFormat> depthFormat;
    if (pass.depthAttachment) {
        depthFormat = pass.depthAttachment->format;
    }
    GraphicsPipelineDescription description{
        .attachmentFormats =
            {.color = TextureFormat::bgra8unorm, .depth = depthFormat},
        .shader = shader,
        .vertexLayout = primitive->vertexLayout,
        .depth = {
            .compare = pass.depthCompare, .writeEnabled = pass.depthWrite
        },
    };
    const auto resolvePipeline = [&] {
        return resolveGraphicsPipeline(description);
    };
    const auto bindPipeline = [&](GraphicsPipelineHandle pipeline) {
        return encoder.setPipeline(pipeline);
    };
    const auto bindVertexBuffer = [&] {
        return encoder.setVertexBuffer({
            .handle = primitive->vertexBuffer,
            .offset = primitive->vertexBufferOffset,
        });
    };
    const auto bindIndexBuffer = [&] {
        return encoder.setIndexBuffer({
            .handle = primitive->indexBuffer,
            .offset = primitive->indexBufferOffset,
        });
    };
    const auto resolveIndices = [&] {
        return primitive->resolveIndexRange(draw.indexRange);
    };
    const auto drawIndices = [&](const IndexRange& indices) {
        encoder.drawIndexed({
            .indexCount = indices.indexCount,
            .firstIndex = indices.firstIndex,
        });
    };
    return kc::startPipeline(resolvePipeline)
        .then(bindPipeline)
        .then(bindVertexBuffer)
        .then(bindIndexBuffer)
        .then(resolveIndices)
        .transform(drawIndices)
        .result();
}

}  // namespace sl
