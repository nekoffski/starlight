#pragma once

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct DirectionalLight;

// Keep the original vector until the user actually changes orientation.
class DirectionalLightValues {
   public:
    static DirectionalLightValues fromLight(const DirectionalLight& light);
    static Result<DirectionalLightValues> fromLightAndAngles(
        const DirectionalLight& light, f32 azimuthDegrees, f32 elevationDegrees
    );

    f32 azimuthDegrees() const { return m_azimuthDegrees; }
    f32 elevationDegrees() const { return m_elevationDegrees; }
    Vec3f directionTo() const { return m_directionTo; }

    Result<void> setAnglesDegrees(f32 azimuth, f32 elevation);
    bool operator==(const DirectionalLightValues&) const = default;

    f32 intensity{1};
    Vec3f color{1.0f};

   private:
    f32 m_azimuthDegrees{};
    f32 m_elevationDegrees{90};
    Vec3f m_directionTo{0, 1, 0};
};

}  // namespace sl
