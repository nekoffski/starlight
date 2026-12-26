#pragma once

#include "starlight/camera/EulerCamera.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Segment3f.hh"

namespace sl::editor {

class ViewportCamera final {
   public:
    ViewportCamera();

    const Camera& camera() const { return m_camera; }
    Result<Segment3f> pickSegment(
        Vec2f normalizedPosition, Vec2u drawableSize
    ) const;
    Result<void> orbit(Vec2f delta);
    Result<void> pan(Vec2f delta, f32 viewportHeight);
    Result<void> zoom(f32 steps);

   private:
    struct Orbit {
        Vec3f pivot{0.0f};
        f32 distance{4.0f};
        f32 yaw{0.22f};
        f32 elevation{0.14f};
    };

    Result<void> setOrbit(const Orbit& orbit);

    EulerCamera m_camera;
    Orbit m_orbit;
};

}  // namespace sl::editor
