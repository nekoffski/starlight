#include "GizmoDrag.hh"

#include <cmath>

namespace sl::editor {
namespace {

// Reject nearly parallel rays and ring samples too close to the pivot.
constexpr f32 minimumAxisSine = .05f;
constexpr f32 minimumPressRadiusFraction = .1f;
constexpr f32 minimumDragRadiusFraction = .05f;
constexpr f32 logicalPixelsPerScaleEFold = 90.f;

}  // namespace

Opt<GizmoDrag> GizmoDrag::begin(
    const GizmoLayout& layout, GizmoHandle handle, const TransformValues& start,
    const ViewportProjection& projection, Vec2f press
) {
    const auto segment = projection.pickSegment(press);
    if (not segment) {
        return {};
    }

    GizmoDrag drag;
    drag.m_start = start;
    drag.m_handleMode = layout.mode;
    drag.m_view = projection;
    drag.m_pressPosition = press;
    drag.m_handle = handle;
    drag.m_radius = layout.radius;
    drag.m_axis = layout.basis[handle.axis];
    if (handle.kind == HandleKind::uniform) {
        return drag;
    }

    drag.m_normal = drag.m_axis;
    if (handle.kind == HandleKind::axis) {
        // Project the ray perpendicular to the axis. The resulting plane
        // contains the axis and faces the pointer ray as closely as possible.
        const auto ray = glm::normalize(segment->end - segment->start);
        drag.m_normal = ray - glm::dot(ray, drag.m_axis) * drag.m_axis;
        if (glm::length(drag.m_normal) < minimumAxisSine) {
            return {};
        }
    }

    const auto hit = segment->intersectPlane(start.position, drag.m_normal);
    if (not hit) {
        return {};
    }

    drag.m_startOffsetWorld = *hit - start.position;
    if (handle.kind == HandleKind::ring) {
        const auto minimumRadius = layout.radius * minimumPressRadiusFraction;
        if (glm::length(drag.m_startOffsetWorld) < minimumRadius) {
            return {};
        }
    }
    return drag;
}

Opt<TransformValues> GizmoDrag::update(
    Vec2f point, const TransformValues& previous
) {
    const auto segment = m_view.pickSegment(point);
    if (not segment) {
        return {};
    }
    if (point == m_pressPosition) {
        m_angle = 0;
        return m_start;
    }

    auto values = m_start;
    if (m_handle.kind == HandleKind::uniform) {
        values.scale *= std::exp(
            (m_pressPosition.y - point.y) / logicalPixelsPerScaleEFold
        );
        return values;
    }

    const auto hit = segment->intersectPlane(m_start.position, m_normal);
    if (not hit) {
        return {};
    }
    const auto offset = *hit - m_start.position;
    const auto delta = offset - m_startOffsetWorld;
    const auto distance = glm::dot(delta, m_axis);

    switch (m_handle.kind) {
        case HandleKind::axis:
            if (m_handleMode == GizmoMode::scale) {
                values.scale[m_handle.axis] *= std::exp(distance / m_radius);
            } else {
                values.position += m_axis * distance;
            }
            break;
        case HandleKind::plane:
            values.position += delta;
            break;
        case HandleKind::ring: {
            if (glm::length(offset) < m_radius * minimumDragRadiusFraction) {
                return {};
            }

            const auto angle = std::atan2(
                glm::dot(m_axis, glm::cross(m_startOffsetWorld, offset)),
                glm::dot(m_startOffsetWorld, offset)
            );
            // Accumulate the shortest step across the atan2 branch cut so
            // the drag can continue through multiple turns.
            m_angle += std::remainder(angle - m_angle, glm::two_pi<f32>());

            const auto initial =
                TransformValues{.rotationDegrees = m_start.rotationDegrees}
                    .matrix();
            if (not initial) {
                return {};
            }

            // A local axis expressed in world space gives the same
            // pre-multiplied delta.
            const auto rotation =
                Mat3f(glm::rotate(Mat4f{1}, m_angle, m_axis)) * Mat3f(*initial);
            const auto rotated = previous.withRotation(rotation);
            if (not rotated) {
                return {};
            }
            return *rotated;
        }
        case HandleKind::uniform:
            break;
    }
    return values;
}

}  // namespace sl::editor
