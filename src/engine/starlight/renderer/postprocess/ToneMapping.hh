#pragma once

#include <kcore/Concepts.hh>

#include "starlight/renderer/frontend/RenderPath.hh"

namespace sl {

struct ToneMappingSettings {
    ShaderHandle shader;
    PrimitiveHandle fullscreenTriangle;
    f32 exposure{1.0f};

    Result<void> validateExposure() const;
};

class ToneMapping : public kc::StaticClass {
   public:
    struct Inputs {
        SurfaceHandle destination;
        FrameColorId sceneColor;
        FrameColorId bloomColor;
        f32 bloomStrength{0.0f};
    };

    /// The destination must match the scene color's pixel extent. At zero
    /// bloom strength, both texture inputs may name the same texture.
    static Result<void> append(
        FramePlan& frame, const Inputs& inputs,
        const ToneMappingSettings& settings
    );
};

}  // namespace sl
