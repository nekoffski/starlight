#pragma once

#include "starlight/renderer/lighting/DirectionalLight.hh"

namespace sl::editor {

// Keep the original vector until the user actually changes orientation.
class DirectionalLightValues {
   public:
    static DirectionalLightValues fromLight(const DirectionalLight& light);
    f32 azimuthDegrees() const { return m_azimuthDegrees; }
    f32 elevationDegrees() const { return m_elevationDegrees; }
    Vec3f directionTo() const { return m_directionTo; }
    Result<void> setAnglesDegrees(f32 azimuth, f32 elevation);

    f32 intensity{1};

   private:
    f32 m_azimuthDegrees{};
    f32 m_elevationDegrees{90};
    Vec3f m_directionTo{0, 1, 0};
};
}  // namespace sl::editor
