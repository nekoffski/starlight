#pragma once

#include <kcore/Concepts.hh>
#include <span>
#include <vector>

#include "RenderScene.hh"
#include "graph/FrameTextureBinding.hh"

namespace sl {

struct PassPlan;
class RenderPassEncoder;

class DrawParameters : public kc::StaticClass {
   public:
    struct PassInputs {
        std::span<const ShaderParameterBlock> parameters;
        std::span<const FrameTextureBinding> textures;
    };

    /// Keeps the draw's own blocks and selects shared pass blocks by name
    /// from shader reflection.
    static std::vector<ShaderParameterBlock> select(
        const ShaderDescription& shader, const RenderItem& item,
        std::span<const ShaderParameterBlock> passParameters
    );

    /// Validates the complete block layout using the pass's declared reads.
    static Result<void> validate(
        const ShaderDescription& shader, const RenderItem& item,
        const PassPlan& pass
    );

    /// Binds the selected blocks and sampled resources to the active pipeline.
    /// Frame texture bindings are borrowed for this call.
    static Result<void> bind(
        RenderPassEncoder& encoder, const ShaderDescription& shader,
        const RenderItem& item, const PassInputs& pass
    );
};

}  // namespace sl
