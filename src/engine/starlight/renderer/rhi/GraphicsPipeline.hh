#pragma once

#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct GraphicsPipelineDescription {
    Opt<TextureFormat> colorFormat{TextureFormat::bgra8unorm};
    ShaderHandle shader;
    VertexLayout vertexLayout;
    DepthState depth;

    bool operator==(const GraphicsPipelineDescription&) const = default;
};

}  // namespace sl
