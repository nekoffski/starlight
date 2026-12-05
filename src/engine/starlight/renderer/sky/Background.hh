#pragma once

#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

struct ClearBackground {};

struct SkyboxBackground {
    TextureHandle texture;
    SamplerHandle sampler;
    ShaderHandle shader;
    PrimitiveHandle fullscreenTriangle;
};

using RenderBackground = std::variant<ClearBackground, SkyboxBackground>;

}  // namespace sl
