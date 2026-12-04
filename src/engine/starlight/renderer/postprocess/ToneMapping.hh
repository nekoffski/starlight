#pragma once

#include "starlight/renderer/frontend/RenderPath.hh"

namespace sl {

struct ToneMappingSettings {
    ShaderHandle shader;
    PrimitiveHandle fullscreenTriangle;
    f32 exposure{1.0f};
};

struct ToneMappingPass {
    PreparedPass pass;
    RenderItem item;
};

// The source and destination must have matching pixel extents.
Result<ToneMappingPass> prepareToneMapping(
    SurfaceHandle destination, FrameColorId source, u64 firstItem,
    const ToneMappingSettings& settings
);

}  // namespace sl
