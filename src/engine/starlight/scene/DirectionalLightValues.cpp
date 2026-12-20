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
    const glm::dvec3 d(light.directionTo);
    const auto horizontal = std::hypot(d.x, d.z);
    values.m_directionTo = light.directionTo;
    values.intensity = light.intensity;
    values.m_azimuthDegrees =
        horizontal == 0 ? 0 : wrapDegrees(glm::degrees(std::atan2(d.x, d.z)));
    values.m_elevationDegrees =
        static_cast<f32>(glm::degrees(std::atan2(d.y, horizontal)));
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
            glm::normalize(glm::dvec3(light.directionTo)),
            glm::dvec3(values.directionTo())
        ) > directionTolerance) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Directional light angles disagree with directionTo"
        );
    }

    values.m_directionTo = light.directionTo;
    values.intensity = light.intensity;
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
    const auto wrapped = wrapDegrees(azimuth);
    const bool changed =
        elevation != m_elevationDegrees ||
        (wrapped != m_azimuthDegrees && std::abs(elevation) != 90);
    m_azimuthDegrees = wrapped;
    m_elevationDegrees = elevation;
    if (changed) {
        const auto a = glm::radians(double(wrapped));
        const auto e = glm::radians(double(elevation));
        m_directionTo = std::abs(elevation) == 90
                            ? Vec3f{0, elevation / 90, 0}
                            : Vec3f{
                                  std::cos(e) * std::sin(a), std::sin(e),
                                  std::cos(e) * std::cos(a)
                              };
    }
    return {};
}

}  // namespace sl
