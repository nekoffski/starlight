#include "RadiancePanorama.hh"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

namespace sl {
namespace {

constexpr f32 maxHalf = 65504.0f;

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

        // Longitude wraps across the panorama seam. Latitude ends at the poles.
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

// A destination texel can cover fractions of source texels when the
// source height is odd. Bounds are in source pixel coordinates.
struct TexelInterval {
    f64 begin;
    f64 end;

    f64 solidAnglePerRadian(f64 radiansPerRow) const {
        return std::cos(begin * radiansPerRow) - std::cos(end * radiansPerRow);
    }

    TexelInterval intersection(i32 pixel) const {
        return {std::max(begin, f64(pixel)), std::min(end, f64(pixel + 1))};
    }

    i32 firstPixel() const { return i32(begin); }
    i32 pastLastPixel() const { return i32(std::ceil(end)); }

    Vec3f integrateLongitude(
        std::span<const Vec3f> row, f32 weight, Vec3f sum
    ) const {
        for (i32 x = firstPixel(); x < pastLastPixel(); ++x) {
            const auto part = intersection(x);
            const auto overlap = f32(part.end - part.begin);
            const auto radiance = glm::min(row[x], Vec3f{maxHalf});
            sum += radiance * (weight * overlap);
        }
        return sum;
    }

    static TexelInterval fromPixel(i32 pixel, f64 scale, i32 limit) {
        return {pixel * scale, std::min((pixel + 1) * scale, f64(limit))};
    }
};

// Reduce by solid angle so a bright texel contributes even when it falls
// between reflection rays. Longitude is linear, latitude shrinks at the poles.
std::vector<Vec3f> reduceLevel(PanoramaView source, i32 height) {
    const auto width = height * 2;
    std::vector<Vec3f> pixels(width * height, Vec3f{0.0f});
    const auto step = std::numbers::pi_v<f64> / f64(source.height);
    const auto scale = f64(source.height) / f64(height);
    for (i32 y = 0; y < height; ++y) {
        const auto rows = TexelInterval::fromPixel(y, scale, source.height);
        const auto area = rows.solidAnglePerRadian(step) * scale;
        for (i32 row = rows.firstPixel(); row < rows.pastLastPixel(); ++row) {
            const auto band = rows.intersection(row).solidAnglePerRadian(step);
            const auto weight = f32(band / area);
            const auto line =
                source.pixels.subspan(row * source.width, source.width);
            for (i32 x = 0; x < width; ++x) {
                const auto columns =
                    TexelInterval::fromPixel(x, scale, source.width);
                const auto index = y * width + x;
                pixels[index] =
                    columns.integrateLongitude(line, weight, pixels[index]);
            }
        }
    }
    return pixels;
}

struct ReflectionSample {
    Vec3f direction;
    PanoramaView source;
};

std::vector<ReflectionSample> reflectionSamples(
    std::span<const PanoramaView> sources, f32 roughness
) {
    constexpr f32 pi = std::numbers::pi_v<f32>;
    constexpr u32 sampleCount = 128;
    constexpr f32 goldenAngle = 2.0f * pi / (std::numbers::phi_v<f32> + 1.0f);
    // All face texels at this roughness reuse the same local hemisphere.
    // The golden angle distributes azimuths without aligning them in rings.
    const auto alpha = roughness * roughness;
    const auto alphaSquared = alpha * alpha;
    const auto texels = f32(sources.front().width * sources.front().height);
    std::vector<ReflectionSample> samples;
    samples.reserve(sampleCount);
    for (u32 i = 0; i < sampleCount; ++i) {
        // With V = N, GGX half-vector slope squared is alpha² u/(1-u).
        // Reflecting V doubles the angle. Reject below-horizon samples.
        const auto u = (f32(i) + 0.5f) / sampleCount;
        const auto slopeSquared = alphaSquared * u / (1.0f - u);
        const auto cosine = (1.0f - slopeSquared) / (1.0f + slopeSquared);
        if (cosine <= 0.0f) {
            break;
        }
        const auto sine = std::sqrt(1.0f - cosine * cosine);
        const auto angle = goldenAngle * f32(i);
        const Vec3f direction{
            sine * std::cos(angle), sine * std::sin(angle), cosine
        };

        // The reflected direction density is D(H)/4. Match one sample's
        // footprint to the mean source texel solid angle at the chosen level.
        const auto ratio =
            (alphaSquared + slopeSquared) / (1.0f + slopeSquared);
        const auto footprint =
            texels * ratio * ratio / (sampleCount * alphaSquared);
        const auto lod = 0.5f * std::log2(std::max(1.0f, footprint));
        const auto index =
            std::min(size_t(std::round(lod)), sources.size() - 1);
        samples.push_back({direction, sources[index]});
    }
    return samples;
}

Vec3f filterRadiance(
    const Vec3f& normal, std::span<const ReflectionSample> samples
) {
    const auto axis =
        std::abs(normal.y) < 0.99f ? Vec3f{0, 1, 0} : Vec3f{1, 0, 0};
    const auto tangent = glm::normalize(glm::cross(axis, normal));
    const auto bitangent = glm::cross(normal, tangent);
    Vec3f sum{0.0f};
    f32 weight = 0.0f;
    for (const auto& [direction, source] : samples) {
        const auto ray = tangent * direction.x + bitangent * direction.y +
                         normal * direction.z;
        sum += glm::min(source.sample(ray), Vec3f{maxHalf}) * direction.z;
        weight += direction.z;
    }
    return sum / weight;
}

Bytes projectLevel(u32 faceSize, const auto& sample) {
    Bytes pixels(
        u64(faceSize) * faceSize * cubeFaceCount * rgba16floatBytesPerPixel
    );
    auto* out = pixels.data();
    const auto clip = [faceSize](u32 pixel) {
        return 2.0f * (f32(pixel) + 0.5f) / f32(faceSize) - 1.0f;
    };
    for (const auto& face : faceAxes) {
        for (u32 y = 0; y < faceSize; ++y) {
            for (u32 x = 0; x < faceSize; ++x) {
                const auto direction =
                    face.center + clip(x) * face.right + clip(y) * face.down;
                const auto rgb = sample(direction);
                const auto packed = glm::packHalf4x16(
                    Vec4f{glm::min(rgb, Vec3f{maxHalf}), 1.0f}
                );
                std::memcpy(out, &packed, sizeof(packed));
                out += sizeof(packed);
            }
        }
    }
    return pixels;
}

}  // namespace

TextureUploadData RadiancePanorama::projectCube(
    u32 faceSize, EnvironmentFilter filter
) const {
    const PanoramaView panorama{pixels, i32(width), i32(height)};
    const auto sharp = [&](const Vec3f& direction) {
        return panorama.sample(direction);
    };
    TextureUploadData cube{
        .width = faceSize,
        .height = faceSize,
        .format = TextureFormat::rgba16float,
        .pixels = projectLevel(faceSize, sharp),
        .shape = TextureShape::cube,
    };
    if (filter == EnvironmentFilter::none || faceSize == 1) {
        return cube;
    }

    // Own the reduced pixels until every borrowed sample has been projected.
    std::vector<std::vector<Vec3f>> reduced;
    std::vector<PanoramaView> sources{panorama};
    while (sources.back().height > 1) {
        const auto source = sources.back();
        const auto nextHeight = source.height / 2;
        const auto& level =
            reduced.emplace_back(reduceLevel(source, nextHeight));
        sources.push_back({level, 2 * nextHeight, nextHeight});
    }

    cube.mipLevels = std::bit_width(faceSize);
    for (u32 level = 1; level < cube.mipLevels; ++level) {
        const auto roughness = f32(level) / f32(cube.mipLevels - 1);
        const auto samples = reflectionSamples(sources, roughness);
        const auto reflected = [&](const Vec3f& direction) {
            return filterRadiance(glm::normalize(direction), samples);
        };
        cube.pixels.append_range(projectLevel(faceSize >> level, reflected));
    }
    return cube;
}

Result<DiffuseIrradiance> RadiancePanorama::bakeDiffuseIrradiance() const {
    constexpr f64 pi = std::numbers::pi_v<f64>;
    constexpr f64 sphereSolidAngle = 4.0 * pi;
    constexpr std::array cosineBands{pi, 2.0 * pi / 3.0, pi / 4.0};
    std::array<glm::dvec3, diffuseIrradianceCoefficientCount> projected;
    projected.fill(glm::dvec3{0.0});
    std::array<f64, diffuseIrradianceCoefficientCount> basisIntegrals{};
    glm::dvec3 radianceIntegral{0.0};

    const f64 longitudeStep = 2.0 * pi / width;
    const f64 colatitudeStep = pi / height;
    for (u32 row = 0; row < height; ++row) {
        const f64 top = row * colatitudeStep;
        const f64 colatitude = top + 0.5 * colatitudeStep;
        const f64 solidAngle =
            longitudeStep * (std::cos(top) - std::cos(top + colatitudeStep));
        const f64 radius = std::sin(colatitude);
        const f64 y = std::cos(colatitude);
        for (u32 column = 0; column < width; ++column) {
            const f64 longitude = (column + 0.5) * longitudeStep - pi;
            const glm::dvec3 direction{
                radius * std::sin(longitude), y, -radius * std::cos(longitude)
            };
            const auto basis = diffuseIrradianceBasis(direction);
            const auto weightedRadiance =
                glm::dvec3{pixels[row * width + column]} * solidAngle;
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
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Diffuse irradiance coefficient is out of range"
            );
        }
        irradiance.coefficients[i] = Vec3f{coefficient};
    }
    return irradiance;
}

}  // namespace sl
