#pragma once

#include "starlight/renderer/frontend/RenderPath.hh"

namespace sl {

struct ToneMappingSettings {
    ShaderHandle shader;
    PrimitiveHandle fullscreenTriangle;
    f32 exposure{1.0f};

    Result<void> validateExposure() const;
};

struct ToneMappingPass {
    PreparedPass pass;
    RenderItem item;
};

struct ToneMappingInputs {
    SurfaceHandle destination;
    FrameColorId sceneColor;
    FrameColorId bloomColor;
    u64 firstItem{0};
    f32 bloomStrength{0.0f};
};

// Scene color and destination must have matching pixel extents.
// At zero strength, bloomColor may alias sceneColor.
Result<ToneMappingPass> prepareToneMapping(
    const ToneMappingInputs& inputs, const ToneMappingSettings& settings
);

}  // namespace sl
