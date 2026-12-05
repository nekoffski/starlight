#pragma once

#include <algorithm>
#include <array>

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

constexpr u32 diffuseIrradianceCoefficientCount = 9;

// Three real SH bands, ordered by degree and then order from -l to +l.
inline std::array<f64, diffuseIrradianceCoefficientCount>
diffuseIrradianceBasis(const glm::dvec3& direction) {
    const auto x = direction.x;
    const auto y = direction.y;
    const auto z = direction.z;
    return {
        0.2820947918,
        0.4886025119 * y,
        0.4886025119 * z,
        0.4886025119 * x,
        1.0925484306 * x * y,
        1.0925484306 * y * z,
        0.3153915653 * (3.0 * z * z - 1.0),
        1.0925484306 * x * z,
        0.5462742153 * (x * x - y * y),
    };
}

struct DiffuseIrradiance {
    // Cosine-convolved irradiance. Diffuse shading supplies 1/pi.
    std::array<Vec3f, diffuseIrradianceCoefficientCount> coefficients{};

    Result<void> validate() const {
        const bool coefficientsAreFinite = std::ranges::all_of(
            coefficients, [](const Vec3f& value) { return isFinite(value); }
        );
        if (not coefficientsAreFinite) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Nonfinite diffuse irradiance coefficient"
            );
        }
        return {};
    }
};

}  // namespace sl
