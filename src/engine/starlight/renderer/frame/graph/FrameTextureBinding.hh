#pragma once

#include <string_view>

#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

enum class FrameTextureKind { depth, color };

/// Pairs a resolved texture with the shader block that receives its table
/// index. The block name is borrowed from the pass during the callback.
struct FrameTextureBinding {
    TextureHandle texture;
    std::string_view parameterName;
    FrameTextureKind kind;
};

}  // namespace sl
