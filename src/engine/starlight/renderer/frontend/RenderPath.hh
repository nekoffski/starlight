#pragma once

#include "RenderRequest.hh"
#include "starlight/renderer/rhi/RenderPass.hh"

namespace sl {

struct PreparedPass {
    Str label;
    std::vector<ColorAttachment> colorAttachments;
    Opt<DepthAttachment> depthAttachment;
    DepthState depth;
    std::vector<ShaderParameterBlock> parameters;
    u64 firstItem{0};
    u64 itemCount{0};
};

struct PreparedFrame {
    std::vector<RenderItem> items;
    std::vector<PreparedPass> passes;
    ShaderResourceDependencies resources;
};

class RenderPath {
   public:
    virtual ~RenderPath() = default;

    virtual Result<PreparedFrame> prepare(RenderRequest request) const = 0;
};

}  // namespace sl
