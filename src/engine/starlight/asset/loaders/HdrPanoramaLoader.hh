#pragma once

#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>

#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"

namespace sl {

class HdrPanoramaLoader : public kc::StaticClass {
   public:
    static Result<TextureUploadData> load(const kc::Path& path, u32 faceSize);
    static Result<TextureUploadData> decode(CBytesView bytes, u32 faceSize);
    static Result<DiffuseIrradiance> decodeDiffuseIrradiance(CBytesView bytes);
};

}  // namespace sl
