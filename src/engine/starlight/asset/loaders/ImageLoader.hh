#pragma once

#include <kcore/Concepts.hh>

#include "starlight/core/Error.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

enum class ImageFormat { png, jpeg };

class ImageLoader : public kc::StaticClass {
   public:
    static Result<TextureUploadData> decode(CBytesView bytes, u64 byteBudget);

    static Result<TextureUploadData> decode(
        CBytesView bytes, ImageFormat format, u64 byteBudget
    );
};

}  // namespace sl
