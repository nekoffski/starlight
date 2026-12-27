#pragma once

#include "GizmoDrag.hh"
#include "scene/SceneSession.hh"

namespace sl::editor {

class TransformGizmo final {
    struct Active {
        GizmoHandle handle;
        GizmoDrag drag;
        TransformPreview preview;
        TransformValues last;
        bool moved{};
    };

   public:
    explicit TransformGizmo(SceneSession& session) : m_session(session) {}

    void setMode(GizmoMode mode);
    void setSpace(GizmoSpace space);
    GizmoMode mode() const { return m_mode; }
    GizmoSpace space() const { return m_space; }

    bool captured() const { return m_active.has_value(); }
    GizmoLayout layout(const ViewportProjection& view) const;

    // A hit consumes the press even when its constraint cannot start.
    bool press(const ViewportProjection& view, Vec2f position);
    void move(const ViewportProjection& view, Vec2f position, f32 threshold);
    void release(const ViewportProjection& view, Vec2f position, f32 threshold);
    void cancel();
    void leave() { m_hover.reset(); }
    void checkProjection(const ViewportProjection& view);

   private:
    SceneSession& m_session;
    GizmoMode m_mode{GizmoMode::move};
    GizmoSpace m_space{GizmoSpace::world};
    Opt<Vec2f> m_hover;
    Opt<Active> m_active;
};

}  // namespace sl::editor
