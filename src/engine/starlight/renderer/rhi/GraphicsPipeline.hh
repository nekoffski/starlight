#pragma once

#include "AttachmentFormats.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"

namespace sl {

struct GraphicsPipelineDescription {
    AttachmentFormats attachmentFormats;
    ShaderHandle shader;
    VertexLayout vertexLayout;
    DepthState depth;

    bool operator==(const GraphicsPipelineDescription&) const = default;
};

}  // namespace sl
