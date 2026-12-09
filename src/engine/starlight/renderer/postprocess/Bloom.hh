#pragma once

#include <kcore/Concepts.hh>
#include <variant>

#include "starlight/renderer/frontend/RenderPath.hh"

namespace sl {

struct BloomFilterShaders {
    ShaderHandle extract;
    ShaderHandle blur;
};

struct BloomSettings {
    BloomFilterShaders filters;
    f32 strength{0.1f};
};

struct DisabledBloom {};
using BloomMode = std::variant<DisabledBloom, BloomSettings>;

class Bloom : public kc::StaticClass {
   public:
    struct Inputs {
        FrameColorId source;
        PrimitiveHandle fullscreenTriangle;
        BloomFilterShaders shaders;
    };

    static Result<void> validateStrength(f32 strength);

    /// Reads an earlier stored frame color and returns the final blur's ID.
    static Result<FrameColorId> append(FramePlan& frame, const Inputs& inputs);
};

}  // namespace sl
