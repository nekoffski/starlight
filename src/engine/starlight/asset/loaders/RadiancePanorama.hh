#pragma once

#include <vector>

#include "EnvironmentFilter.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"

namespace sl {

// Linear RGB in a decoded 2:1 panorama, north pole first. The center
// faces world -Z and increasing longitude turns toward +X.
struct RadiancePanorama {
    u32 width;
    u32 height;
    std::vector<Vec3f> pixels;

    TextureUploadData projectCube(u32 faceSize, EnvironmentFilter filter) const;
    Result<DiffuseIrradiance> bakeDiffuseIrradiance() const;
};

}  // namespace sl
