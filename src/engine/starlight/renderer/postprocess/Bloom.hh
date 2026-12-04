#pragma once

#include <array>
#include <span>

#include "starlight/renderer/frontend/RenderPath.hh"

namespace sl {

struct BloomFilterShaders {
    ShaderHandle extract;
    ShaderHandle blur;
};

struct BloomFilterInputs {
    std::span<const ColorTextureDescription> colorTextures;
    FrameColorId source;
    u64 firstItem{0};
    PrimitiveHandle fullscreenTriangle;
};

struct BloomFilterPass {
    ColorTextureDescription texture;
    PreparedPass pass;
    RenderItem item;
};

struct BloomFilterPlan {
    std::array<BloomFilterPass, 3> passes;
    FrameColorId output;
};

// Append the targets after inputs.colorTextures and the items at
// inputs.firstItem. Record the filter passes in the returned order.
Result<BloomFilterPlan> prepareBloomFilter(
    const BloomFilterInputs& inputs, BloomFilterShaders shaders
);

}  // namespace sl
