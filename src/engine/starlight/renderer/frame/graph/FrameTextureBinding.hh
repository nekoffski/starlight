#pragma once

#include <string_view>
#include <variant>

#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

/// Destination in a shader block of count depth indices. The zero-based
/// index selects a block entry, independently of the GPU texture handle.
struct DepthArrayElement {
    static constexpr u32 maxCount = 128;
    u32 index;
    u32 count;
};

struct ScalarDepth {};
struct ColorTextureIndex {};
using DepthDestination = std::variant<ScalarDepth, DepthArrayElement>;
using TextureDestination =
    std::variant<ScalarDepth, DepthArrayElement, ColorTextureIndex>;

/// Pairs a resolved texture with the shader block that receives its table
/// index. The block name is borrowed from the pass during the callback.
struct FrameTextureBinding {
    TextureHandle texture;
    std::string_view parameterName;
    TextureDestination destination;
};

}  // namespace sl
