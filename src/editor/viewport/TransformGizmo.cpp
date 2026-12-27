#include "TransformGizmo.hh"

#include <utility>

namespace sl::editor {

void TransformGizmo::setMode(GizmoMode mode) {
    if (not captured()) {
        m_mode = mode;
    }
}

void TransformGizmo::setSpace(GizmoSpace space) {
    if (not captured() && m_mode != GizmoMode::scale) {
        m_space = space;
    }
}

void TransformGizmo::checkProjection(const ViewportProjection& view) {
    if (not m_active) {
        return;
    }

    const auto& frozen = m_active->drag.projection();
    const bool projectionChanged = view.size != frozen.size ||
                                   view.pixels != frozen.pixels ||
                                   view.worldToClip != frozen.worldToClip;
    if (projectionChanged) {
        cancel();
    }
}

GizmoLayout TransformGizmo::layout(const ViewportProjection& view) const {
    const auto selected = m_session.selectedEntity();
    if (not selected) {
        return {};
    }
    const auto values = m_session.transformValues(*selected);
    if (not values) {
        return {};
    }

    auto result = GizmoLayout::make(*values, view, m_mode, m_space);
    const auto highlight = m_active  ? Opt<GizmoHandle>{m_active->handle}
                           : m_hover ? result.hitTest(*m_hover)
                                     : Opt<GizmoHandle>{};
    for (auto& triangle : result.triangles) {
        if (triangle.handle == highlight) {
            triangle.color = {1, .87f, .36f, 1};
        }
    }
    return result;
}

bool TransformGizmo::press(const ViewportProjection& view, Vec2f position) {
    if (captured()) {
        return true;
    }

    const auto shapes = layout(view);
    const auto handle = shapes.hitTest(position);
    if (not handle) {
        return false;
    }

    const auto target = *m_session.selectedEntity();
    const auto start = *m_session.transformValues(target);
    auto drag = GizmoDrag::begin(shapes, *handle, start, view, position);
    if (not drag) {
        // A degenerate constraint still owns the press over a visible handle.
        return true;
    }

    auto preview = m_session.beginTransformPreview(target);
    if (preview) {
        m_active.emplace(Active{*handle, *drag, std::move(*preview), start});
    }
    return true;
}

void TransformGizmo::move(
    const ViewportProjection& view, Vec2f position, f32 threshold
) {
    checkProjection(view);
    m_hover = position;
    if (not m_active) {
        return;
    }

    auto& active = *m_active;
    const auto delta = glm::abs(position - active.drag.pressPosition());
    if (not active.moved && delta.x + delta.y < threshold) {
        return;
    }

    active.moved = true;
    const auto candidate = active.drag.update(position, active.last);
    if (not candidate) {
        return;
    }
    if (active.preview.update(*candidate) && m_active) {
        m_active->last = *candidate;
    }
}

void TransformGizmo::release(
    const ViewportProjection& view, Vec2f position, f32 threshold
) {
    if (not captured()) {
        return;
    }

    move(view, position, threshold);
    if (m_active) {
        // Clear capture before commit synchronously notifies observers.
        auto edit = std::move(m_active->preview);
        m_active.reset();
        edit.commit();
    }
}

void TransformGizmo::cancel() {
    m_hover.reset();
    if (m_active) {
        // Keep the edit alive until capture clears. Rollback in its
        // destructor can synchronously notify observers.
        auto edit = std::move(m_active->preview);
        m_active.reset();
    }
}

}  // namespace sl::editor
