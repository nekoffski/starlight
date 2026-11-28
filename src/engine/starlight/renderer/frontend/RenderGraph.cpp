#include "RenderGraph.hh"

#include <unordered_set>

namespace sl {
namespace {

Result<void> validateDepthReads(
    std::span<const TextureHandle> depthReads,
    const std::unordered_set<TextureHandle>& storedDepth,
    Opt<TextureHandle> depthTarget
) {
    for (const auto texture : depthReads) {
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
    }
    return {};
}

}  // namespace

void RenderGraph::addRenderPass(
    RenderGraphPassDescription description, RenderPassCallback record
) {
    m_passes.push_back({std::move(description), std::move(record)});
}

Result<void> RenderGraph::record(RenderPassRecorder& recorder) {
    std::unordered_set<TextureHandle> storedDepth;
    for (const auto& pass : m_passes) {
        const auto& graphPass = pass.description;
        RenderPassDescription description{
            .label = graphPass.label,
            .colorAttachments = graphPass.colorAttachments,
            .depthAttachment = graphPass.depthAttachment,
        };
        const auto depthTarget = description.depthAttachment
                                     ? description.depthAttachment->texture
                                     : std::nullopt;
        const auto r = validateDepthReads(
            graphPass.sampledDepthOutputs, storedDepth, depthTarget
        );
        if (not r) {
            return r;
        }

        // Invalidate older contents so a skipped rewrite cannot satisfy a read.
        if (depthTarget) {
            storedDepth.erase(*depthTarget);
        }

        if (const auto r = recorder.renderPass(description, pass.record);
            not r) {
            const bool skip =
                graphPass.unavailableSurface ==
                    UnavailableSurfacePolicy::skipPass &&
                r.error().code() == ErrorCode::renderSurfaceNotDrawable;
            if (skip) {
                continue;
            }
            return r;
        }

        if (depthTarget &&
            description.depthAttachment->storeOp == StoreOp::store) {
            storedDepth.insert(*depthTarget);
        }
    }
    return {};
}

}  // namespace sl
