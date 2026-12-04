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

struct PreparedFrame {
    std::vector<RenderItem> items;
    std::vector<PreparedPass> passes;
    // FrameDepthId is an index into this list.
    std::vector<DepthTextureDescription> depthTextures;
    ShaderResourceDependencies resources;
    // FrameColorId is an index into this list.
    std::vector<ColorTextureDescription> colorTextures;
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
