#pragma once

#include "Texture.hh"
#include "starlight/core/Error.hh"

namespace sl {

enum class DepthFormat { depth32float };

struct DepthTextureDescription {
    u32 width{0};
    u32 height{0};
    DepthFormat format{DepthFormat::depth32float};
    TextureShape shape{TextureShape::texture2D};

    Result<void> validate() const;
    bool operator==(const DepthTextureDescription&) const = default;
};

enum class DepthCompare {
    never,
    less,
    equal,
    lessEqual,
    greater,
    notEqual,
    greaterEqual,
    always
};

struct DepthState {
    DepthCompare compare{DepthCompare::always};
    bool writeEnabled{false};

    Result<void> validate(Opt<DepthFormat> attachmentFormat) const;

    bool operator==(const DepthState&) const = default;
};

}  // namespace sl
