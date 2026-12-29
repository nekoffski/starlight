#pragma once

#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>

#include "EnvironmentFilter.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"

namespace sl {

struct EnvironmentMapData {
    TextureUploadData radiance;
    DiffuseIrradiance diffuseIrradiance;
};

class HdrPanoramaLoader : public kc::StaticClass {
   public:
    static Result<TextureUploadData> load(const kc::Path& path, u32 faceSize);
    static Result<EnvironmentMapData> loadEnvironmentMap(
        const kc::Path& path, u32 faceSize,
        EnvironmentFilter filter = EnvironmentFilter::none
    );
    static Result<TextureUploadData> decode(
        CBytesView bytes, u32 faceSize,
        EnvironmentFilter filter = EnvironmentFilter::none
    );
    static Result<DiffuseIrradiance> decodeDiffuseIrradiance(CBytesView bytes);
};

}  // namespace sl
