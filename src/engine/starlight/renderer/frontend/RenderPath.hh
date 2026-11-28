#pragma once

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
    ShaderResourceDependencies resources;
};

class RenderPath {
   public:
    virtual ~RenderPath() = default;

    virtual Result<PreparedFrame> prepare(RenderRequest request) const = 0;
};

}  // namespace sl
