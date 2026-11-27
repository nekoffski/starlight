#pragma once

#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct AttachmentFormats {
    Opt<TextureFormat> color;
    Opt<DepthFormat> depth;

    bool operator==(const AttachmentFormats&) const = default;
};

}  // namespace sl
