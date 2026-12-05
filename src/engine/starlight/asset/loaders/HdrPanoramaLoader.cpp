#include "HdrPanoramaLoader.hh"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <iterator>
#include <limits>
#include <numbers>
#include <ranges>
#include <span>
#include <string_view>
#include <vector>

#include "starlight/math/Math.hh"

namespace sl {
namespace {

constexpr u64 maxEncodedBytes = 64 * 1024 * 1024;
constexpr u32 maxPanoramaWidth = 4096;
constexpr u32 maxCubeFaceSize = 1024;
constexpr f32 maxHalf = 65504.0f;
constexpr u32 rgbeChannels = 4;

auto invalidPanorama(const char* message) {
    return Error::unexpected(kc::ErrorCode::invalidArgument, message);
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

struct FaceAxes {
    Vec3f center;
    Vec3f right;
    Vec3f down;
};

// Inverse cube face mapping for top-to-bottom rows in CubeFace order.
constexpr std::array<FaceAxes, cubeFaceCount> faceAxes{{
    {{1, 0, 0}, {0, 0, -1}, {0, -1, 0}},
    {{-1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
    {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}},
    {{0, -1, 0}, {1, 0, 0}, {0, 0, -1}},
    {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}},
    {{0, 0, -1}, {-1, 0, 0}, {0, -1, 0}},
}};

struct PanoramaView {
    std::span<const Vec3f> pixels;
    i32 width;
    i32 height;

    Vec3f sample(const Vec3f& direction) const {
        constexpr f32 pi = std::numbers::pi_v<f32>;
        const auto longitude = std::atan2(direction.x, -direction.z);
        const auto latitude =
            std::atan2(direction.y, std::hypot(direction.x, direction.z));
        const auto x = (0.5f + longitude / (2.0f * pi)) * f32(width) - 0.5f;
        const auto y = (0.5f - latitude / pi) * f32(height) - 0.5f;
        const auto x0 = i32(std::floor(x));
        const auto y0 = i32(std::floor(y));

        const auto texel = [&](i32 column, i32 row) -> const Vec3f& {
            const auto wrapped = (column + width) % width;
            const auto clamped = std::clamp(row, 0, height - 1);
            return pixels[clamped * width + wrapped];
        };
        const auto top =
            glm::mix(texel(x0, y0), texel(x0 + 1, y0), x - f32(x0));
        const auto bottom =
            glm::mix(texel(x0, y0 + 1), texel(x0 + 1, y0 + 1), x - f32(x0));
        return glm::mix(top, bottom, y - f32(y0));
    }
};

TextureUploadData projectCube(const PanoramaView& panorama, u32 faceSize) {
    TextureUploadData cube{
        .width = faceSize,
        .height = faceSize,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(
            u64(faceSize) * faceSize * cubeFaceCount * rgba16floatBytesPerPixel
        ),
        .shape = TextureShape::cube,
    };
    auto* out = cube.pixels.data();
    const auto clip = [faceSize](u32 pixel) {
        return 2.0f * (f32(pixel) + 0.5f) / f32(faceSize) - 1.0f;
    };
    for (const auto& face : faceAxes) {
        for (u32 y = 0; y < faceSize; ++y) {
            for (u32 x = 0; x < faceSize; ++x) {
                const auto direction =
                    face.center + clip(x) * face.right + clip(y) * face.down;
                const auto rgb =
                    glm::min(panorama.sample(direction), Vec3f{maxHalf});
                const auto packed = glm::packHalf4x16(Vec4f{rgb, 1.0f});
                std::memcpy(out, &packed, sizeof(packed));
                out += sizeof(packed);
            }
        }
    }
    return cube;
}

struct DecodedPanorama {
    u32 width;
    u32 height;
    std::vector<Vec3f> pixels;
};

Result<DecodedPanorama> decodePanorama(CBytesView bytes) {
    const auto source = parseHeader(bytes);
    if (not source) {
        return Error::unexpected(source.error());
    }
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
    return DecodedPanorama{source->width, source->height, std::move(*pixels)};
}

Result<DiffuseIrradiance> bakeDiffuseIrradiance(
    const DecodedPanorama& panorama
) {
    constexpr f64 pi = std::numbers::pi_v<f64>;
    constexpr f64 sphereSolidAngle = 4.0 * pi;
    constexpr std::array cosineBands{pi, 2.0 * pi / 3.0, pi / 4.0};
    std::array<glm::dvec3, diffuseIrradianceCoefficientCount> projected;
    projected.fill(glm::dvec3{0.0});
    std::array<f64, diffuseIrradianceCoefficientCount> basisIntegrals{};
    glm::dvec3 radianceIntegral{0.0};

    const f64 longitudeStep = 2.0 * pi / panorama.width;
    const f64 colatitudeStep = pi / panorama.height;
    for (u32 row = 0; row < panorama.height; ++row) {
        const f64 top = row * colatitudeStep;
        const f64 colatitude = top + 0.5 * colatitudeStep;
        const f64 solidAngle =
            longitudeStep * (std::cos(top) - std::cos(top + colatitudeStep));
        const f64 radius = std::sin(colatitude);
        const f64 y = std::cos(colatitude);
        for (u32 column = 0; column < panorama.width; ++column) {
            const f64 longitude = (column + 0.5) * longitudeStep - pi;
            const glm::dvec3 direction{
                radius * std::sin(longitude), y, -radius * std::cos(longitude)
            };
            const auto basis = diffuseIrradianceBasis(direction);
            const auto weightedRadiance =
                glm::dvec3{panorama.pixels[row * panorama.width + column]} *
                solidAngle;
            radianceIntegral += weightedRadiance;
            for (u32 i = 0; i < projected.size(); ++i) {
                projected[i] += weightedRadiance * basis[i];
                basisIntegrals[i] += solidAngle * basis[i];
            }
        }
    }

    DiffuseIrradiance irradiance;
    const auto meanRadiance = radianceIntegral / sphereSolidAngle;
    // Remove the sampled basis mean so coarse grids preserve uniform light.
    for (u32 i = 0; i < projected.size(); ++i) {
        const auto band = i == 0 ? 0 : (i < 4 ? 1 : 2);
        const auto radiance =
            i == 0 ? projected[i]
                   : projected[i] - meanRadiance * basisIntegrals[i];
        const auto coefficient = radiance * cosineBands[band];
        const glm::dvec3 maxCoefficient{std::numeric_limits<f32>::max()};
        if (glm::any(glm::greaterThan(glm::abs(coefficient), maxCoefficient))) {
            return invalidPanorama(
                "Diffuse irradiance coefficient is out of range"
            );
        }
        irradiance.coefficients[i] = Vec3f{coefficient};
    }
    return irradiance;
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
    const kc::Path& path, u32 faceSize
) {
    if (faceSize == 0 || faceSize > maxCubeFaceSize) {
        return invalidPanorama("HDR cube face size must be between 1 and 1024");
    }
    const auto bytes = readPanorama(path);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }
    const auto panorama = decodePanorama(*bytes);
    if (not panorama) {
        return Error::unexpected(panorama.error());
    }
    const auto irradiance = bakeDiffuseIrradiance(*panorama);
    if (not irradiance) {
        return Error::unexpected(irradiance.error());
    }
    return EnvironmentMapData{
        .radiance = projectCube(
            {panorama->pixels, i32(panorama->width), i32(panorama->height)},
            faceSize
        ),
        .diffuseIrradiance = *irradiance,
    };
}

Result<TextureUploadData> HdrPanoramaLoader::decode(
    CBytesView bytes, u32 faceSize
) {
    if (faceSize == 0 || faceSize > maxCubeFaceSize) {
        return invalidPanorama("HDR cube face size must be between 1 and 1024");
    }
    const auto panorama = decodePanorama(bytes);
    if (not panorama) {
        return Error::unexpected(panorama.error());
    }
    return projectCube(
        {panorama->pixels, i32(panorama->width), i32(panorama->height)},
        faceSize
    );
}

Result<DiffuseIrradiance> HdrPanoramaLoader::decodeDiffuseIrradiance(
    CBytesView bytes
) {
    const auto panorama = decodePanorama(bytes);
    if (not panorama) {
        return Error::unexpected(panorama.error());
    }
    return bakeDiffuseIrradiance(*panorama);
}

}  // namespace sl
