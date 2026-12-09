#include "Renderer.hh"

#include <algorithm>
#include <kcore/Functional.hh>
#include <string_view>
#include <thread>
#include <unordered_set>

#include "ForwardRenderPath.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {
namespace {

Result<void> validateViewParameterNames(const PassPlan& pass) {
    std::unordered_set<std::string_view> names;
    const auto& description = pass.description;
    names.reserve(
        pass.parameters.size() + description.frameDepthReads.size() +
        description.frameColorReads.size()
    );
    const auto validateName = [&](const Str& name) -> Result<void> {
        if (not names.insert(name).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate view parameter block: {}", name
            );
        }
        return {};
    };
    for (const auto& block : pass.parameters) {
        if (const auto r = validateName(block.name); not r) {
            return r;
        }
    }
    for (const auto& read : description.frameDepthReads) {
        if (read.parameterName.empty()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame depth read requires a parameter name"
            );
        }
        if (const auto r = validateName(read.parameterName); not r) {
            return r;
        }
    }
    for (const auto& read : description.frameColorReads) {
        if (const auto r = validateName(read.parameterName); not r) {
            return r;
        }
    }
    return {};
}

Result<void> validateFrameColorTable(
    const ShaderDescription& shader, u32 count
) {
    bool hasColorArray = false;
    for (const auto& table : shader.resourceTables) {
        for (const auto& array : table.arrays) {
            if (array.kind != ShaderResourceKind::colorTexture) {
                continue;
            }
            if (array.count < count || array.count > resourceTableCapacity) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Frame color texture array cannot cover the texture table"
                );
            }
            hasColorArray = true;
        }
    }
    if (not hasColorArray) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame color read requires a color texture array"
        );
    }
    return {};
}

Result<void> validateSampledResourceIndex(
    const ShaderDescription& shader, ShaderResourceKind kind, u32 index,
    bool requireArray = true
) {
    bool hasArray = false;
    for (const auto& table : shader.resourceTables) {
        for (const auto& array : table.arrays) {
            if (array.kind != kind) {
                continue;
            }
            hasArray = true;
            if (index >= array.count) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Sampled resource index exceeds shader array capacity"
                );
            }
        }
    }
    if (requireArray && not hasArray) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader lacks sampled resource array"
        );
    }
    return {};
}

Result<void> validateDrawBatches(
    std::span<const DrawBatch> batches, u64 itemCount,
    Opt<DepthFormat> depthFormat
) {
    for (const auto& batch : batches) {
        const bool validRange = batch.firstItem <= itemCount &&
                                batch.itemCount <= itemCount - batch.firstItem;
        if (not validRange) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid pass draw range"
            );
        }
        if (const auto r = batch.depth.validate(depthFormat); not r) {
            return r;
        }
    }
    return {};
}

}  // namespace

Renderer::Renderer(const Config& config, RenderDevice& device)
    : m_config(config),
      m_device(device),
      m_resourcePool(config, device),
      m_drawListEncoder(device, m_resourcePool) {}

FrameProgress Renderer::processPendingFrame() {
    if (not hasPendingFrames()) {
        return FrameProgress::noPendingFrame;
    }

    const auto& frame = m_pendingFrames.front();
    KCORE_NAMED_DEFER(frameDropper) { m_pendingFrames.pop(); };

    const auto r = m_device.trySubmitFrame([this, &frame](auto& recorder) {
        return m_drawListEncoder.encode(recorder, frame);
    });

    if (not r) [[unlikely]] {
        if (r.error().code() == ErrorCode::tooManyFramesInFlight) {
            frameDropper.dismiss();
            return FrameProgress::slotBusy;
        }
        log::error("Failed to record frame: {}", r.error());
    }
    return FrameProgress::consumed;
}

void Renderer::flush() {
    while (hasPendingFrames()) {
        if (processPendingFrame() == FrameProgress::slotBusy) {
            std::this_thread::sleep_for(frameSlotRetryDelay);
        }
    }
}

Result<void> Renderer::submit(RenderRequest request) {
    return submit(std::move(request), ForwardRenderPath{});
}

Result<void> Renderer::submit(RenderRequest request, const RenderPath& path) {
    if (m_pendingFrames.size() >= m_config.renderer.maxFramesInFlight) {
        return Error::unexpected(
            ErrorCode::tooManyFrameRequests, "Too many frame requests"
        );
    }

    auto frame = path.prepare(std::move(request), [this](ShaderHandle shader) {
        return m_device.getShaderDescription(shader);
    });
    if (not frame) {
        return Error::unexpected(frame.error());
    }
    if (const auto r = validateFrame(*frame); not r) {
        return r;
    }

    m_pendingFrames.push(std::move(*frame));
    return {};
}

Result<void> Renderer::validateFrame(const FramePlan& frame) {
    if (const auto& drawable = frame.requiredDrawable) {
        if (drawable->size.x == 0 || drawable->size.y == 0 ||
            not m_device.hasSurface(drawable->surface)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid required frame drawable"
            );
        }
    }
    FrameColorValidation colorPlan{frame.colorTextures, frame.depthTextures};
    for (const auto& pass : frame.passes) {
        if (const auto r = colorPlan.validatePass(pass.description); not r) {
            return r;
        }
        if (const auto r = validatePass(pass, frame); not r) {
            return r;
        }
    }

    if (const auto r = m_device.validateResources(frame.resources); not r) {
        return r;
    }

    for (u64 i = 0; i < frame.items.size(); ++i) {
        if (const auto r = validateItem(frame, i); not r) {
            return r;
        }
    }
    return {};
}

Result<void> Renderer::validatePass(
    const PassPlan& pass, const FramePlan& frame
) const {
    const auto& description = pass.description;
    const bool hasDepth =
        description.depthAttachment || description.frameDepthOutput;
    const bool hasColor = not description.colorAttachments.empty() ||
                          description.frameColorOutput;
    if (not hasColor && not hasDepth) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Render pass requires an attachment"
        );
    }
    auto depthFormat =
        description.depthAttachment.transform([](const DepthAttachment& depth) {
            return depth.format;
        });
    if (const auto& depth = description.frameDepthOutput) {
        if (description.depthAttachment) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Render pass requires a single depth attachment"
            );
        }
        const auto r = depth->validate(frame.depthTextures);
        if (not r) {
            return r;
        }
        depthFormat = frame.depthTextures[depth->id.value].format;
    }
    const auto r =
        validateDrawBatches(pass.batches, frame.items.size(), depthFormat);
    if (not r) {
        return r;
    }
    for (const auto& read : description.frameDepthReads) {
        if (const auto r = read.validate(frame.depthTextures); not r) {
            return r;
        }
    }
    for (const auto& attachment : description.colorAttachments) {
        const auto* surface = std::get_if<SurfaceHandle>(&attachment.target);
        if (not surface || not m_device.hasSurface(*surface)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid view surface"
            );
        }
    }

    const auto depthTexture =
        description.depthAttachment.and_then(&DepthAttachment::textureHandle);
    if (depthTexture) {
        const auto r =
            m_device.validateResources({.textures = {*depthTexture}});
        if (not r) {
            return r;
        }
    }

    return validateViewParameterNames(pass);
}

Result<void> Renderer::validateItem(const FramePlan& frame, u64 itemIndex) {
    const auto& item = frame.items[itemIndex];
    if (not frame.resources.containsAll(item.sampledResources)) {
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

    if (const auto r = validateSampledResourceBindings(item, *shader); not r) {
        return r;
    }
    const auto r =
        validateItemParameters(*shader, item, frame.passes, itemIndex);
    if (not r) {
        return r;
    }

    for (const auto& draw : item.primitives) {
        if (const auto r = validatePrimitive(*shader, draw); not r) {
            return r;
        }
    }
    return {};
}

Result<void> Renderer::validateSampledResourceBindings(
    const RenderItem& item, const ShaderDescription& shader
) const {
    for (const auto& requirement : item.textureRequirements) {
        if (not std::ranges::contains(
                item.sampledResources.textures, requirement.texture
            )) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Texture kind requirement needs a declared draw dependency"
            );
        }
        const auto kind = m_device.sampledTextureKind(requirement.texture);
        if (not kind) {
            return Error::unexpected(kind.error());
        }
        if (*kind != requirement.kind) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Sampled texture kind mismatch"
            );
        }

        const auto r =
            validateSampledResourceIndex(shader, *kind, requirement.texture.id);
        if (not r) {
            return r;
        }
    }
    const bool requireSamplerArray = not item.textureRequirements.empty();
    for (const auto sampler : item.sampledResources.samplers) {
        const auto r = validateSampledResourceIndex(
            shader, ShaderResourceKind::sampler, sampler.id, requireSamplerArray
        );
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> Renderer::validateItemParameters(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const PassPlan> passes, u64 itemIndex
) const {
    if (passes.empty()) {
        return ShaderParameterValidator::validateAll(
            shader.uniforms, item.parameters
        );
    }
    for (const auto& pass : passes) {
        const bool selected = std::ranges::any_of(
            pass.batches, [itemIndex](const DrawBatch& batch) {
                return batch.contains(itemIndex);
            }
        );
        if (not selected) {
            continue;
        }
        auto blocks =
            m_drawListEncoder.resolveParameters(shader, item, pass.parameters);
        for (const auto& read : pass.description.frameDepthReads) {
            if (m_drawListEncoder.usesParameter(shader, read.parameterName)) {
                // The index is resolved during recording. Validation needs the
                // block's name and size.
                blocks.push_back(read.parameterBlock());
            }
        }
        const auto& colorReads = pass.description.frameColorReads;
        if (not colorReads.empty()) {
            const auto count = std::min<u32>(
                m_config.renderer.maxTextures, resourceTableCapacity
            );
            if (const auto r = validateFrameColorTable(shader, count); not r) {
                return r;
            }
            for (const auto& read : colorReads) {
                blocks.push_back(read.parameterBlock());
            }
        }
        const auto r =
            ShaderParameterValidator::validateAll(shader.uniforms, blocks);
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> Renderer::validatePrimitive(
    const ShaderDescription& shader, const PrimitiveDraw& draw
) {
    const auto* geometry = m_resourcePool.getPrimitive(draw.primitive);
    if (not geometry) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid primitive dependency"
        );
    }

    const auto indices = geometry->resolveIndexRange(draw.indexRange);
    if (not indices) {
        return Error::unexpected(indices.error());
    }
    if (not shader.vertexInputs) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader does not declare vertex inputs"
        );
    }

    return validateVertexCompatibility(
        geometry->vertexLayout, *shader.vertexInputs
    );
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
    m_drawListEncoder.destroyPipelinesForShader(handle);
    m_device.destroyShader(handle);
}

}  // namespace sl
