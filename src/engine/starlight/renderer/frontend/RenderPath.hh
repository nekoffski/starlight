#pragma once

#include <functional>

#include "RenderGraph.hh"
#include "RenderRequest.hh"

namespace sl {

struct DrawBatch {
    u64 firstItem{0};
    u64 itemCount{0};
    DepthState depth;

    bool contains(u64 itemIndex) const {
        return itemIndex >= firstItem && itemIndex - firstItem < itemCount;
    }
};

struct PassPlan {
    RenderGraphPassDescription description;
    std::vector<ShaderParameterBlock> parameters;
    // Recorded in order using the same attachments and pass parameters.
    std::vector<DrawBatch> batches;
};

struct DrawableExtent {
    SurfaceHandle surface;
    Vec2u size;
};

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
