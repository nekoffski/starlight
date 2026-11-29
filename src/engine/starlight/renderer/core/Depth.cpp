#include "Depth.hh"

#include "Texture.hh"

namespace sl {

Result<void> DepthTextureDescription::validate() const {
    const bool validSize = width > 0 && width <= maxTextureDimension2D &&
                           height > 0 && height <= maxTextureDimension2D;
    const bool validShape = shape == TextureShape::texture2D ||
                            (shape == TextureShape::cube && width == height);
    if (not validSize || not validShape ||
        format != DepthFormat::depth32float) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth texture description"
        );
    }
    return {};
}

Result<void> DepthState::validate(Opt<DepthFormat> attachmentFormat) const {
    const bool validFormat =
        not attachmentFormat || *attachmentFormat == DepthFormat::depth32float;
    const bool validComparison =
        compare >= DepthCompare::never && compare <= DepthCompare::always;
    if (not validFormat || not validComparison) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unsupported depth state"
        );
    }
    const bool usesDepth = compare != DepthCompare::always || writeEnabled;
    if (usesDepth && not attachmentFormat) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Depth testing or writes require a depth attachment"
        );
    }
    return {};
}

}  // namespace sl
