#pragma once

#include <functional>

#include "RenderGraph.hh"
#include "RenderRequest.hh"

namespace sl {

struct PreparedPass {
    RenderGraphPassDescription description;
    DepthState depth;
    std::vector<ShaderParameterBlock> parameters;
    u64 firstItem{0};
    u64 itemCount{0};
};

struct DrawableExtent {
    SurfaceHandle surface;
    Vec2u size;
};

struct PreparedFrame {
    std::vector<RenderItem> items;
    std::vector<PreparedPass> passes;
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

    virtual Result<PreparedFrame> prepare(
        RenderRequest request, const ShaderLookup& lookupShader
    ) const = 0;
};

}  // namespace sl
