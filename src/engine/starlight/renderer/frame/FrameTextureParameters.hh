#pragma once

#include "graph/FrameTextureBinding.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"

namespace sl {

/// Shader block for a sampled depth texture. The availability flag lets a
/// shader skip a view's disabled shadow map while keeping slot zero a valid
/// texture index. Padding preserves the shader's 16-byte layout.
struct FrameDepthTextureIndex {
    u32 textureIndex{0};
    u32 available{0};
    u32 padding[2]{};
};

static_assert(sizeof(FrameDepthTextureIndex) == 16);

/// The default block marks a shadow map unavailable for that view.
inline ShaderParameterBlock depthTextureParameter(
    std::string_view name, FrameDepthTextureIndex index = {}
) {
    return ShaderParameterBlock::fromValue(Str{name}, index);
}

inline ShaderParameterBlock colorTextureParameter(
    std::string_view name, u32 index
) {
    return ShaderParameterBlock::fromValue(Str{name}, Vec4u{index, 0, 0, 0});
}

inline ShaderParameterBlock textureParameter(
    const FrameTextureBinding& binding
) {
    if (std::holds_alternative<ScalarDepth>(binding.destination)) {
        return depthTextureParameter(
            binding.parameterName,
            {.textureIndex = binding.texture.id, .available = 1}
        );
    }
    log::expect(
        std::holds_alternative<ColorTextureIndex>(binding.destination),
        "Indexed depth reads must be grouped before binding"
    );
    return colorTextureParameter(binding.parameterName, binding.texture.id);
}

}  // namespace sl
