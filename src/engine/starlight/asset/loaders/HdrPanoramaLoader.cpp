#include "HdrPanoramaLoader.hh"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

#include "RadiancePanorama.hh"
#include "starlight/math/Math.hh"

namespace sl {
namespace {

constexpr u64 maxEncodedBytes = 64 * 1024 * 1024;
constexpr u32 maxPanoramaWidth = 4096;
constexpr u32 maxCubeFaceSize = 1024;
constexpr u32 rgbeChannels = 4;

auto invalidPanorama(const char* message) {
    return Error::unexpected(kc::ErrorCode::invalidArgument, message);
}

Result<void> validateFaceSize(u32 faceSize) {
    if (faceSize == 0 || faceSize > maxCubeFaceSize) {
        return invalidPanorama("HDR cube face size must be between 1 and 1024");
    }
    return {};
}

struct PanoramaSource {
    u32 width;
    u32 height;
    CBytesView pixels;
};

Result<PanoramaSource> parseHeader(CBytesView bytes) {
    if (bytes.empty() || bytes.size() > maxEncodedBytes) {
        return invalidPanorama("Invalid HDR panorama file size");
    }
    const std::string_view text{
        reinterpret_cast<const char*>(bytes.data()), bytes.size()
    };
    const auto headerEnd = text.find("\n\n");
    if (headerEnd == text.npos || (not text.starts_with("#?RADIANCE\n") &&
                                   not text.starts_with("#?RGBE\n"))) {
        return invalidPanorama("Invalid Radiance HDR header");
    }
    const auto header = text.substr(0, headerEnd + 1);
    auto formats = std::views::split(header, '\n') |
                   std::views::filter([](const auto& line) {
                       return std::string_view{line}.starts_with("FORMAT=");
                   });
    const auto format = formats.begin();
    if (format == formats.end() ||
        std::string_view{*format} != "FORMAT=32-bit_rle_rgbe" ||
        std::next(format) != formats.end()) {
        return invalidPanorama(
            "HDR panorama requires one RGBE format declaration"
        );
    }
    const auto dimensionsStart = headerEnd + 2;
    const auto dimensionsEnd = text.find('\n', dimensionsStart);
    if (dimensionsEnd == text.npos) {
        return invalidPanorama("Missing HDR panorama resolution");
    }

    const auto dimensions =
        text.substr(dimensionsStart, dimensionsEnd - dimensionsStart);
    if (not dimensions.starts_with("-Y ")) {
        return invalidPanorama("HDR panorama must use -Y then +X order");
    }
    u32 height = 0;
    u32 width = 0;
    const auto y =
        std::from_chars(dimensions.data() + 3, dimensions.end(), height);
    constexpr std::string_view nextAxis = " +X ";
    if (y.ec != std::errc{} ||
        not std::string_view{y.ptr, dimensions.end()}.starts_with(nextAxis)) {
        return invalidPanorama("HDR panorama must use -Y then +X order");
    }
    const auto x =
        std::from_chars(y.ptr + nextAxis.size(), dimensions.end(), width);
    if (x.ec != std::errc{} || x.ptr != dimensions.end() || width == 0 ||
        width > maxPanoramaWidth || width % 2 != 0 || width / 2 != height) {
        return invalidPanorama(
            "HDR panorama must be 2:1 and at most 4096 wide"
        );
    }
    return PanoramaSource{width, height, bytes.subspan(dimensionsEnd + 1)};
}

class RgbeReader {
   public:
    explicit RgbeReader(CBytesView bytes) : m_bytes(bytes) {}

    CBytesView take(u64 count) {
        if (count > m_bytes.size()) {
            return {};
        }
        const auto bytes = m_bytes.first(count);
        m_bytes = m_bytes.subspan(count);
        return bytes;
    }

    bool empty() const { return m_bytes.empty(); }

   private:
    CBytesView m_bytes;
};

using Rgbe = std::array<Byte, rgbeChannels>;

Vec3f radiance(const Rgbe& pixel) {
    constexpr int exponentBias = 128 + 8;
    const auto scale =
        pixel[3] == 0 ? 0.0f : std::ldexp(1.0f, int(pixel[3]) - exponentBias);
    return Vec3f{pixel[0], pixel[1], pixel[2]} * scale;
}

Result<std::vector<Vec3f>> decodeFlat(const PanoramaSource& source) {
    const auto pixelCount = u64(source.width) * source.height;
    if (source.pixels.size() != pixelCount * rgbeChannels) {
        return invalidPanorama("Invalid flat RGBE pixel count");
    }
    std::vector<Vec3f> pixels;
    pixels.reserve(pixelCount);
    for (u64 offset = 0; offset < source.pixels.size();
         offset += rgbeChannels) {
        const auto channels = source.pixels.subspan(offset, rgbeChannels);
        if (channels[0] == 1 && channels[1] == 1 && channels[2] == 1) {
            return invalidPanorama("Legacy RGBE runs are unsupported");
        }
        pixels.push_back(
            radiance({channels[0], channels[1], channels[2], channels[3]})
        );
    }
    return pixels;
}

// Radiance stores each scanline as four independently compressed channels.
Result<Bytes> decodeChannel(RgbeReader& reader, u32 width) {
    Bytes channel;
    channel.reserve(width);
    constexpr u32 runFlag = 128;
    while (channel.size() < width) {
        const auto control = reader.take(1);
        if (control.empty()) {
            return invalidPanorama("Truncated RGBE packet");
        }
        const bool repeat = control.front() > runFlag;
        const u32 count = repeat ? control.front() - runFlag : control.front();
        if (count == 0 || count > width - channel.size()) {
            return invalidPanorama("Invalid RGBE packet length");
        }
        const auto data = reader.take(repeat ? 1 : count);
        if (data.empty()) {
            return invalidPanorama("Truncated RGBE packet data");
        }
        if (repeat) {
            channel.insert(channel.end(), count, data.front());
        } else {
            channel.append_range(data);
        }
    }
    return channel;
}

Result<std::vector<Vec3f>> decodeRle(const PanoramaSource& source) {
    RgbeReader reader{source.pixels};
    const Rgbe rowHeader{2, 2, Byte(source.width >> 8), Byte(source.width)};
    std::vector<Vec3f> pixels;
    pixels.reserve(u64(source.width) * source.height);
    std::array<Bytes, rgbeChannels> channels;
    for (u32 row = 0; row < source.height; ++row) {
        if (not std::ranges::equal(reader.take(rowHeader.size()), rowHeader)) {
            return invalidPanorama("Invalid RGBE scanline header");
        }
        for (auto& channel : channels) {
            auto decoded = decodeChannel(reader, source.width);
            if (not decoded) {
                return Error::unexpected(decoded.error());
            }
            channel = std::move(*decoded);
        }
        for (u32 x = 0; x < source.width; ++x) {
            pixels.push_back(radiance(
                {channels[0][x], channels[1][x], channels[2][x], channels[3][x]}
            ));
        }
    }
    if (not reader.empty()) {
        return invalidPanorama("Unexpected data after HDR panorama");
    }
    return pixels;
}

Result<RadiancePanorama> decodePanorama(CBytesView bytes) {
    const auto source = parseHeader(bytes);
    if (not source) {
        return Error::unexpected(source.error());
    }
    // A flat stream can start with the same two bytes as a scanline.
    // The RGBE format reserves the marker only for widths of at least eight.
    constexpr std::array<Byte, 2> rleStart{2, 2};
    constexpr u32 minRleWidth = 8;
    const bool isRle = source->width >= minRleWidth &&
                       source->pixels.size() >= 4 &&
                       std::ranges::starts_with(source->pixels, rleStart) &&
                       source->pixels[2] < 128;
    auto pixels = isRle ? decodeRle(*source) : decodeFlat(*source);
    if (not pixels) {
        return Error::unexpected(pixels.error());
    }
    return RadiancePanorama{source->width, source->height, std::move(*pixels)};
}

Result<Bytes> readPanorama(const kc::Path& path) {
    const kc::FileSystem filesystem;
    const auto size = filesystem.fileSize(path);
    if (not size) {
        return Error::unexpected(size.error());
    }
    if (*size == 0 || *size > maxEncodedBytes) {
        return invalidPanorama("Invalid HDR panorama file size");
    }
    auto file = filesystem.openFile(path, kc::FileMode::read);
    if (not file) {
        return Error::unexpected(file.error());
    }
    Bytes bytes(*size);
    auto remaining = BytesView{bytes};
    while (not remaining.empty()) {
        const auto count = (*file)->read(remaining);
        if (not count) {
            return Error::unexpected(count.error());
        }
        if (*count == 0) {
            return invalidPanorama(
                "HDR panorama file was truncated during read"
            );
        }
        remaining = remaining.subspan(*count);
    }
    std::array<Byte, 1> trailing;
    const auto count = (*file)->read(trailing);
    if (not count) {
        return Error::unexpected(count.error());
    }
    if (*count != 0) {
        return invalidPanorama("HDR panorama file grew during read");
    }
    return bytes;
}

}  // namespace

Result<TextureUploadData> HdrPanoramaLoader::load(
    const kc::Path& path, u32 faceSize
) {
    const auto bytes = readPanorama(path);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }
    return decode(*bytes, faceSize);
}

Result<EnvironmentMapData> HdrPanoramaLoader::loadEnvironmentMap(
    const kc::Path& path, u32 faceSize, EnvironmentFilter filter
) {
    if (const auto valid = validateFaceSize(faceSize); not valid) {
        return Error::unexpected(valid.error());
    }
    const auto bytes = readPanorama(path);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }
    const auto panorama = decodePanorama(*bytes);
    if (not panorama) {
        return Error::unexpected(panorama.error());
    }
    const auto irradiance = panorama->bakeDiffuseIrradiance();
    if (not irradiance) {
        return Error::unexpected(irradiance.error());
    }
    return EnvironmentMapData{
        .radiance = panorama->projectCube(faceSize, filter),
        .diffuseIrradiance = *irradiance,
    };
}

Result<TextureUploadData> HdrPanoramaLoader::decode(
    CBytesView bytes, u32 faceSize, EnvironmentFilter filter
) {
    if (const auto valid = validateFaceSize(faceSize); not valid) {
        return Error::unexpected(valid.error());
    }
    const auto panorama = decodePanorama(bytes);
    if (not panorama) {
        return Error::unexpected(panorama.error());
    }
    return panorama->projectCube(faceSize, filter);
}

Result<DiffuseIrradiance> HdrPanoramaLoader::decodeDiffuseIrradiance(
    CBytesView bytes
) {
    const auto panorama = decodePanorama(bytes);
    if (not panorama) {
        return Error::unexpected(panorama.error());
    }
    return panorama->bakeDiffuseIrradiance();
}

}  // namespace sl
