#pragma once

#include "starlight/camera/EulerCamera.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Segment3f.hh"

namespace sl::editor {

struct ViewportProjection {
    Opt<Vec2f> project(Vec3f point) const;
    Result<Segment3f> pickSegment(Vec2f position) const;

    Mat4f worldToClip;
    Vec2f size;
    Vec2u pixels;
};

class ViewportCamera final {
    struct Orbit {
        Vec3f pivot{0.0f};
        f32 distance{4.0f};
        f32 yaw{0.22f};
        f32 elevation{0.14f};
    };

   public:
    ViewportCamera();

    const Camera& camera() const { return m_camera; }
    Result<ViewportProjection> projection(Vec2f size, Vec2u drawableSize) const;
    Result<void> centerOn(Vec3f pivot);
    Result<void> orbit(Vec2f delta);
    Result<void> pan(Vec2f delta, f32 viewportHeight);
    Result<void> zoom(f32 steps);

   private:
    Result<void> setOrbit(const Orbit& orbit);

    EulerCamera m_camera;
    Orbit m_orbit;
};

}  // namespace sl::editor
