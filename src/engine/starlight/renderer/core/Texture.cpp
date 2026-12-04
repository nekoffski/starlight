#include "Texture.hh"

#include <algorithm>
#include <unordered_set>

namespace sl {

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
