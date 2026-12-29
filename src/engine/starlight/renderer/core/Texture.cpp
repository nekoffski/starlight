#include "Texture.hh"

#include <algorithm>
#include <bit>
#include <unordered_set>

namespace sl {

TextureUploadLayout TextureUploadLayout::nextLevel() const {
    // Additional levels are supported only for square HDR cubes.
    const auto edge = bytesPerRow / rgba16floatBytesPerPixel;
    const auto nextEdge = edge / 2;
    return {
        .bytesPerRow = nextEdge * rgba16floatBytesPerPixel,
        .bytesPerSlice = nextEdge * nextEdge * rgba16floatBytesPerPixel,
        .sliceCount = sliceCount,
        .offset = offset + bytesPerSlice * sliceCount,
    };
}

Result<TextureUploadLayout> TextureUploadData::layout() const {
    const bool validDimensions = width > 0 && width <= maxTextureDimension2D &&
                                 height > 0 && height <= maxTextureDimension2D;
    const bool validImage = shape == TextureShape::texture2D &&
                            (format == TextureFormat::rgba8unorm ||
                             format == TextureFormat::rgba8unormSrgb);
    const bool validCube = shape == TextureShape::cube && width == height &&
                           format == TextureFormat::rgba16float;
    const auto maxLevels = validCube ? std::bit_width(width) : 1u;
    if (not validDimensions || (not validImage && not validCube) ||
        mipLevels == 0 || mipLevels > maxLevels) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid texture upload description"
        );
    }

    const auto pixelBytes =
        validCube ? rgba16floatBytesPerPixel : rgba8BytesPerPixel;
    const u64 rowBytes = u64(width) * pixelBytes;
    const TextureUploadLayout layout{
        .bytesPerRow = rowBytes,
        .bytesPerSlice = rowBytes * height,
        .sliceCount = validCube ? cubeFaceCount : 1,
    };
    auto last = layout;
    for (u32 level = 1; level < mipLevels; ++level) {
        last = last.nextLevel();
    }
    if (pixels.size() != last.offset + last.bytesPerSlice * last.sliceCount) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid texture upload byte count"
        );
    }
    return layout;
}

Result<void> ColorTextureDescription::validate() const {
    const bool validSize = width > 0 && width <= maxTextureDimension2D &&
                           height > 0 && height <= maxTextureDimension2D;
    if (not validSize || format != TextureFormat::rgba16float) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid color texture description"
        );
    }
    return {};
}

void ShaderResourceDependencies::mergeWith(
    const ShaderResourceDependencies& other
) {
    if (this != &other) {
        textures.insert(
            textures.end(), other.textures.begin(), other.textures.end()
        );
        samplers.insert(
            samplers.end(), other.samplers.begin(), other.samplers.end()
        );
    }
    std::unordered_set<TextureHandle> seenTextures;
    std::erase_if(textures, [&](TextureHandle handle) {
        return not seenTextures.insert(handle).second;
    });
    std::unordered_set<SamplerHandle> seenSamplers;
    std::erase_if(samplers, [&](SamplerHandle handle) {
        return not seenSamplers.insert(handle).second;
    });
}

bool ShaderResourceDependencies::containsAll(
    const ShaderResourceDependencies& other
) const {
    const bool containsTextures =
        std::ranges::all_of(other.textures, [&](TextureHandle handle) {
            return std::ranges::contains(textures, handle);
        });
    const bool containsSamplers =
        std::ranges::all_of(other.samplers, [&](SamplerHandle handle) {
            return std::ranges::contains(samplers, handle);
        });
    return containsTextures && containsSamplers;
}

}  // namespace sl
