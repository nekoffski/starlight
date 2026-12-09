#pragma once

#include <functional>

#include "RenderRequest.hh"
#include "graph/FramePass.hh"

namespace sl {

/// Selects a contiguous range in the frame's draw list. Several batches can
/// share a pass's attachments while using distinct depth states.
struct DrawBatch {
    u64 firstItem{0};
    u64 itemCount{0};
    DepthState depth;

    bool contains(u64 itemIndex) const {
        return itemIndex >= firstItem && itemIndex - firstItem < itemCount;
    }
};

/// Couples one pass's attachment and texture declarations to its draws.
/// Batches run in order with the same attachments and pass parameters.
struct PassPlan {
    FramePassDescription description;
    std::vector<ShaderParameterBlock> parameters;
    std::vector<DrawBatch> batches;
};

/// Captures the surface size used when planning offscreen attachments.
/// Recording compares it with the acquired drawable before using those sizes.
struct DrawableExtent {
    SurfaceHandle surface;
    Vec2u size;
};

/// Owns the ordered draws, passes, and frame texture descriptions from
/// preparation through recording. The queued plan survives a busy frame slot,
/// and recording resolves its texture IDs when a slot is available.
struct FramePlan {
    std::vector<RenderItem> items;
    std::vector<PassPlan> passes;
    // FrameDepthId is an index into this list.
    std::vector<DepthTextureDescription> depthTextures;
    ShaderResourceDependencies resources;
    // FrameColorId is an index into this list.
    std::vector<ColorTextureDescription> colorTextures;
    // Drop this frame if the acquired drawable differs from the view snapshot.
    Opt<DrawableExtent> requiredDrawable;
};

class RenderPath {
   public:
    using ShaderLookup = std::function<const ShaderDescription*(ShaderHandle)>;

    virtual ~RenderPath() = default;

    virtual Result<FramePlan> prepare(
        RenderRequest request, const ShaderLookup& lookupShader
    ) const = 0;
};

}  // namespace sl
