#include "DirectionalLightValues.hh"

#include <cmath>

#include "starlight/renderer/lighting/DirectionalLight.hh"

namespace sl {
namespace {

f32 wrapDegrees(double angle) {
    auto wrapped = std::fmod(angle, 360.0);
    if (wrapped < 0) {
        wrapped += 360;
    }
    const auto value = static_cast<f32>(wrapped);
    return value == 360 ? 0 : value;
}

}  // namespace

DirectionalLightValues DirectionalLightValues::fromLight(
    const DirectionalLight& light
) {
    DirectionalLightValues values;
    const Vec3d direction(light.directionTo);
    const auto horizontal = std::hypot(direction.x, direction.z);
    values.m_directionTo = light.directionTo;
    values.intensity = light.intensity;
    values.color = light.color;
    values.m_azimuthDegrees =
        horizontal == 0
            ? 0
            : wrapDegrees(glm::degrees(std::atan2(direction.x, direction.z)));
    values.m_elevationDegrees =
        static_cast<f32>(glm::degrees(std::atan2(direction.y, horizontal)));
    return values;
}

Result<DirectionalLightValues> DirectionalLightValues::fromLightAndAngles(
    const DirectionalLight& light, f32 azimuthDegrees, f32 elevationDegrees
) {
    if (const auto valid = light.validate(); not valid) {
        return Error::unexpected(valid.error());
    }

    const bool validAzimuth = std::isfinite(azimuthDegrees) &&
                              azimuthDegrees >= 0 && azimuthDegrees < 360;
    const bool validElevation =
        std::isfinite(elevationDegrees) && std::abs(elevationDegrees) <= 90;
    if (not validAzimuth || not validElevation) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid stored directional light angles"
        );
    }

    DirectionalLightValues values;
    log::expect(values.setAnglesDegrees(azimuthDegrees, elevationDegrees));

    // Float angle conversion can introduce small differences from the
    // normalized vector. Preserve the actual stored vector and magnitude.
    constexpr double directionTolerance = 2e-6;
    if (glm::distance(
            glm::normalize(Vec3d(light.directionTo)),
            Vec3d(values.directionTo())
        ) > directionTolerance) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Directional light angles disagree with directionTo"
        );
    }

    values.m_directionTo = light.directionTo;
    values.intensity = light.intensity;
    values.color = light.color;
    return values;
}

Result<void> DirectionalLightValues::setAnglesDegrees(
    f32 azimuth, f32 elevation
) {
    if (not std::isfinite(azimuth) || not std::isfinite(elevation) ||
        std::abs(elevation) > 90) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Enter finite angles with elevation between −90° and 90°"
        );
    }

    const auto wrappedAzimuthDegrees = wrapDegrees(azimuth);
    const bool directionChanged = elevation != m_elevationDegrees ||
                                  (wrappedAzimuthDegrees != m_azimuthDegrees &&
                                   std::abs(elevation) != 90);
    m_azimuthDegrees = wrappedAzimuthDegrees;
    m_elevationDegrees = elevation;

    if (directionChanged) {
        const auto azimuthRadians = glm::radians(double(wrappedAzimuthDegrees));
        const auto elevationRadians = glm::radians(double(elevation));
        m_directionTo =
            std::abs(elevation) == 90
                ? Vec3f{0, elevation / 90, 0}
                : Vec3f{
                      std::cos(elevationRadians) * std::sin(azimuthRadians),
                      std::sin(elevationRadians),
                      std::cos(elevationRadians) * std::cos(azimuthRadians)
                  };
    }
    return {};
}

}  // namespace sl
