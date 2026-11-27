#pragma once

#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct AttachmentFormats {
    Opt<TextureFormat> color;
    Opt<DepthFormat> depth;

    bool operator==(const AttachmentFormats&) const = default;
};

struct GraphicsPipelineDescription {
    AttachmentFormats attachmentFormats;
    ShaderHandle shader;
    VertexLayout vertexLayout;
    DepthState depth;

    bool operator==(const GraphicsPipelineDescription&) const = default;
};

}  // namespace sl
