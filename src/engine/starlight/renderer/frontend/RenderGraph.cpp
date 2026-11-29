#include "RenderGraph.hh"

#include <array>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace sl {
namespace {

Result<void> validateDepthRead(
    TextureHandle texture, const std::unordered_set<TextureHandle>& storedDepth,
    Opt<TextureHandle> depthTarget
) {
    if (depthTarget == texture) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Render pass samples its own depth attachment"
        );
    }
    if (not storedDepth.contains(texture)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Sampled depth requires an earlier pass that stored it"
        );
    }
    return {};
}

Result<std::vector<FrameDepthBinding>> resolveFrameDepthReads(
    std::span<const FrameDepthRead> reads,
    const std::unordered_map<u32, TextureHandle>& outputs,
    const std::unordered_set<TextureHandle>& storedDepth,
    Opt<TextureHandle> depthTarget
) {
    std::vector<FrameDepthBinding> bindings;
    bindings.reserve(reads.size());
    for (const auto& read : reads) {
        const auto output = outputs.find(read.id.value);
        if (output == outputs.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Missing frame depth output: {}", read.id.value
            );
        }
        const auto texture = output->second;
        const auto r = validateDepthRead(texture, storedDepth, depthTarget);
        if (not r) {
            return Error::unexpected(r.error());
        }
        bindings.push_back(
            {.texture = texture, .parameter = read.parameterBlock(texture.id)}
        );
    }
    return bindings;
}

}  // namespace

Result<void> FrameDepthOutput::validate() const {
    if (not std::isfinite(clearDepth) || clearDepth < 0.0f ||
        clearDepth > 1.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth clear value"
        );
    }
    if (texture.shape != TextureShape::texture2D) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth output requires a 2D texture"
        );
    }
    return texture.validate();
}

ShaderParameterBlock FrameDepthRead::parameterBlock(u32 textureIndex) const {
    return ShaderParameterBlock::fromValue(
        parameterName, std::array<u32, 4>{textureIndex, 0, 0, 0}
    );
}

void RenderGraph::addRenderPass(
    RenderGraphPassDescription description, RenderGraphPassCallback record
) {
    m_passes.push_back({std::move(description), std::move(record)});
}

Result<void> RenderGraph::record(RenderPassRecorder& recorder) {
    std::unordered_set<TextureHandle> storedDepth;
    std::unordered_map<u32, TextureHandle> frameDepth;
    for (const auto& pass : m_passes) {
        const auto& graphPass = pass.description;
        RenderPassDescription description{
            .label = graphPass.label,
            .colorAttachments = graphPass.colorAttachments,
            .depthAttachment = graphPass.depthAttachment,
        };
        if (const auto& output = graphPass.frameDepthOutput; output) {
            const bool conflictingOutput =
                description.depthAttachment ||
                frameDepth.contains(output->id.value);
            if (conflictingOutput) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Conflicting frame depth output: {}", output->id.value
                );
            }
            if (const auto r = output->validate(); not r) {
                return r;
            }
            const auto texture =
                recorder.acquireSampledDepthTexture(output->texture);
            if (not texture) {
                return Error::unexpected(texture.error());
            }
            frameDepth.emplace(output->id.value, *texture);
            description.depthAttachment = DepthAttachment{
                .target = DepthTexture2D{*texture},
                .format = output->texture.format,
                .clearDepth = output->clearDepth,
                .storeOp = StoreOp::store,
            };
        }

        const auto& depth = description.depthAttachment;
        const auto depthTarget =
            depth.and_then(&DepthAttachment::textureHandle);
        for (const auto texture : graphPass.sampledDepthOutputs) {
            const auto r = validateDepthRead(texture, storedDepth, depthTarget);
            if (not r) {
                return r;
            }
        }
        const auto bindings = resolveFrameDepthReads(
            graphPass.frameDepthReads, frameDepth, storedDepth, depthTarget
        );
        if (not bindings) {
            return Error::unexpected(bindings.error());
        }

        // Invalidate older contents so a skipped rewrite cannot satisfy a read.
        if (depthTarget) {
            storedDepth.erase(*depthTarget);
        }

        const auto encodePass = [&](RenderPassEncoder& encoder) {
            return pass.record(encoder, *bindings);
        };
        const auto r = recorder.renderPass(description, encodePass);
        if (not r) {
            const bool skip =
                graphPass.unavailableSurface ==
                    UnavailableSurfacePolicy::skipPass &&
                r.error().code() == ErrorCode::renderSurfaceNotDrawable;
            if (skip) {
                continue;
            }
            return r;
        }

        if (depth && depth->storeOp == StoreOp::store) {
            if (const auto* flat =
                    std::get_if<DepthTexture2D>(&depth->target)) {
                storedDepth.insert(flat->texture);
            }
        }
    }
    return {};
}

}  // namespace sl
