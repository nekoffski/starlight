#pragma once

#include "GizmoLayout.hh"

namespace sl::editor {

class GizmoDrag {
   public:
    static Opt<GizmoDrag> begin(
        const GizmoLayout& layout, GizmoHandle handle,
        const TransformValues& start, const ViewportProjection& projection,
        Vec2f press
    );

    Opt<TransformValues> update(Vec2f point, const TransformValues& previous);

    const ViewportProjection& projection() const { return m_view; }
    Vec2f pressPosition() const { return m_pressPosition; }

   private:
    ViewportProjection m_view;
    TransformValues m_start;
    GizmoHandle m_handle;
    GizmoMode m_handleMode;
    Vec2f m_pressPosition;

    Vec3f m_axis;
    Vec3f m_normal{};
    Vec3f m_startOffsetWorld{};
    f32 m_radius;
    f32 m_angle{};
};

}  // namespace sl::editor
