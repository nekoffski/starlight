#pragma once

#include "Texture.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"

namespace sl {

struct EnvironmentMap {
    TextureRef radiance;
    DiffuseIrradiance diffuseIrradiance;
};

}  // namespace sl
