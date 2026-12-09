#pragma once

#include <kcore/Concepts.hh>
#include <span>
#include <string_view>
#include <vector>

#include "RenderScene.hh"
#include "graph/FrameTextureBinding.hh"

namespace sl {

class DrawParameters : public kc::StaticClass {
   public:
    /// Keeps the draw's own blocks and selects shared pass blocks by name
    /// from shader reflection.
    static std::vector<ShaderParameterBlock> select(
        const ShaderDescription& shader, const RenderItem& item,
        std::span<const ShaderParameterBlock> passParameters
    );

    /// Color reads are required for every draw in the pass. Depth reads are
    /// selected only when the shader declares the named block.
    static bool selectsFrameTexture(
        const ShaderDescription& shader, FrameTextureKind kind,
        std::string_view parameterName
    );
};

}  // namespace sl
