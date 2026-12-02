#include "ImageLoader.hh"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include <stb_image.h>

namespace sl {
namespace {

bool matchesFormat(CBytesView bytes, ImageFormat format) {
    // stb can stop decoding before the final marker in a truncated image.
    constexpr std::array<Byte, 8> pngStart{137, 80, 78, 71, 13, 10, 26, 10};
    constexpr std::array<Byte, 12> pngEnd{0,   0,   0,   0,  'I', 'E',
                                          'N', 'D', 174, 66, 96,  130};
    constexpr std::array<Byte, 3> jpegStart{255, 216, 255};
    constexpr std::array<Byte, 2> jpegEnd{255, 217};

    switch (format) {
        case ImageFormat::png:
            return std::ranges::starts_with(bytes, pngStart) &&
                   std::ranges::ends_with(bytes, pngEnd);
        case ImageFormat::jpeg:
            return std::ranges::starts_with(bytes, jpegStart) &&
                   std::ranges::ends_with(bytes, jpegEnd);
    }
    return false;
}

}  // namespace

Result<TextureUploadData> ImageLoader::decode(
    CBytesView bytes, u64 byteBudget
) {
    const auto format = matchesFormat(bytes, ImageFormat::png)
                            ? ImageFormat::png
                            : ImageFormat::jpeg;
    return decode(bytes, format, byteBudget);
}

Result<TextureUploadData> ImageLoader::decode(
    CBytesView bytes, ImageFormat format, u64 byteBudget
) {
    const bool validEncoding =
        bytes.size() <= std::numeric_limits<int>::max() &&
        matchesFormat(bytes, format);
    if (not validEncoding) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid or incomplete PNG/JPEG"
        );
    }

    const auto size = static_cast<int>(bytes.size());
    int width = 0;
    int height = 0;
    int channels = 0;
    const bool validDimensions =
        stbi_info_from_memory(bytes.data(), size, &width, &height, &channels) &&
        width > 0 && height > 0 && u32(width) <= maxTextureDimension2D &&
        u32(height) <= maxTextureDimension2D;
    if (not validDimensions) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid PNG/JPEG dimensions"
        );
    }
    const u64 decodedSize = u64(width) * u64(height) * rgba8BytesPerPixel;
    if (decodedSize > byteBudget) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Model exceeds the decoded image byte limit"
        );
    }

    int decodedWidth = 0;
    int decodedHeight = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
        stbi_load_from_memory(
            bytes.data(), size, &decodedWidth, &decodedHeight, &channels,
            STBI_rgb_alpha
        ),
        stbi_image_free,
    };
    if (not pixels || decodedWidth != width || decodedHeight != height) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Failed to decode PNG/JPEG"
        );
    }

    return TextureUploadData{
        .width = u32(width),
        .height = u32(height),
        .pixels = Bytes(pixels.get(), pixels.get() + decodedSize),
    };
}

}  // namespace sl
