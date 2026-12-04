#pragma once

#include "RenderResource.hh"
#include "starlight/core/Error.hh"

namespace sl {

enum class TextureFormat {
    bgra8unorm,
    rgba8unorm,
    rgba8unormSrgb,
    bgra8unormSrgb,
    rgba16float
};

enum class TextureShape { texture2D, cube };

// Values follow the standard cube texture layer order.
enum class CubeFace : u32 {
    positiveX,
    negativeX,
    positiveY,
    negativeY,
    positiveZ,
    negativeZ,
};

// Texture/sampler handle IDs are stable shader table indices until destruction.
constexpr u32 resourceTableCapacity = 64;
constexpr u32 maxTextureDimension2D = 16384;
constexpr u32 rgba8BytesPerPixel = 4;

struct TextureUploadData {
    u32 width{0};
    u32 height{0};
    TextureFormat format{TextureFormat::rgba8unorm};
    Bytes pixels;
};

struct ColorTextureDescription {
    u32 width{0};
    u32 height{0};
    TextureFormat format{TextureFormat::rgba16float};

    Result<void> validate() const;
    bool operator==(const ColorTextureDescription&) const = default;
};

enum class TextureFilter { nearest, linear };
enum class TextureAddressMode { repeat, clampToEdge };

struct SamplerDescription {
    TextureFilter filter{TextureFilter::nearest};
    TextureAddressMode addressMode{TextureAddressMode::repeat};
};

struct ShaderResourceDependencies {
    std::vector<TextureHandle> textures;
    std::vector<SamplerHandle> samplers;

    // Merges into this list in first-seen order, deduplicating complete
    // handles.
    void mergeWith(const ShaderResourceDependencies& other);
    bool containsAll(const ShaderResourceDependencies& other) const;
};

}  // namespace sl
