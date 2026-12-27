#include "GizmoLayout.hh"

#include <algorithm>
#include <array>
#include <cmath>

namespace sl::editor {
namespace {

// Screen distances use Qt logical pixels. Areas use their squares.
constexpr f32 handleLength = 86;
constexpr f32 hitSlop = 5;
constexpr f32 minimumDoubleTriangleArea = .001f;
constexpr f32 minimumLineLength = .01f;
constexpr f32 minimumRingAreaRatio = .055f;
constexpr f32 minimumPlaneArea = 40;
constexpr f32 planeInnerFraction = .22f;
constexpr f32 planeOuterFraction = .42f;

constexpr f32 strokeWidth = 3;
constexpr f32 shaftStart = 11;
constexpr f32 shaftInset = 9;
constexpr f32 minimumAxisLength = shaftStart + shaftInset;
constexpr f32 arrowLength = 14;
constexpr f32 arrowHalfWidth = 6;
constexpr f32 scaleTipSize = 11;
constexpr f32 uniformHandleSize = 12;

constexpr std::array<Vec4f, 3> colors{
    {{1, .27f, .25f, 1}, {.35f, .86f, .36f, 1}, {.28f, .61f, 1, 1}}
};

f32 cross2(Vec2f a, Vec2f b) { return a.x * b.y - a.y * b.x; }

f32 edgeDistance(Vec2f p, Vec2f a, Vec2f b) {
    const auto d = b - a;
    const auto t = std::clamp(glm::dot(p - a, d) / glm::length2(d), 0.f, 1.f);
    return glm::length(p - a - d * t);
}

}  // namespace

void GizmoLayout::triangle(GizmoHandle h, Vec2f a, Vec2f b, Vec2f c) {
    const auto area = cross2(b - a, c - a);
    if (not std::isfinite(area) || std::abs(area) < minimumDoubleTriangleArea) {
        return;
    }

    // Hit testing expects a nonpositive cross product along every edge.
    if (area > 0) {
        std::swap(b, c);
    }

    const auto color = h.kind == HandleKind::uniform
                           ? Vec4f{.93f, .93f, .93f, 1}
                           : colors[h.axis];
    triangles.push_back({.a = a, .b = b, .c = c, .color = color, .handle = h});
}

void GizmoLayout::line(GizmoHandle h, Vec2f a, Vec2f b, f32 width) {
    if (glm::length(b - a) < minimumLineLength) {
        return;
    }

    const auto n = glm::normalize(Vec2f{a.y - b.y, b.x - a.x}) * width * .5f;
    triangle(h, a - n, b - n, b + n);
    triangle(h, a - n, b + n, a + n);
}

Opt<GizmoHandle> GizmoLayout::hitTest(Vec2f point) const {
    Opt<GizmoHandle> hit;
    f32 best = hitSlop;

    for (const auto& t : triangles) {
        const bool inside = cross2(t.b - t.a, point - t.a) <= 0 &&
                            cross2(t.c - t.b, point - t.b) <= 0 &&
                            cross2(t.a - t.c, point - t.c) <= 0;
        const auto distance = inside ? 0.f
                                     : std::min(
                                           {edgeDistance(point, t.a, t.b),
                                            edgeDistance(point, t.b, t.c),
                                            edgeDistance(point, t.c, t.a)}
                                       );

        // Later triangles are drawn on top and win equal-distance hits.
        if (distance <= best) {
            best = distance;
            hit = t.handle;
        }
    }
    return hit;
}

GizmoLayout GizmoLayout::make(
    const TransformValues& values, const ViewportProjection& view,
    GizmoMode mode, GizmoSpace space
) {
    GizmoLayout result{};
    result.mode = mode;
    result.size = view.size;

    const auto pivot = values.position;
    const auto center = view.project(pivot);
    if (not center) {
        return result;
    }
    result.center = *center;

    const auto rotation =
        TransformValues{.rotationDegrees = values.rotationDegrees}.matrix();
    if (not rotation) {
        return result;
    }
    result.basis = space == GizmoSpace::local || mode == GizmoMode::scale
                       ? Mat3f(*rotation)
                       : Mat3f{1};

    // Convert the desired screen length to world units at the pivot depth.
    const auto clip = view.worldToClip * Vec4f{pivot, 1};
    const auto verticalScale =
        glm::length(Vec3f(glm::transpose(view.worldToClip)[1]));
    result.radius = 2 * handleLength * clip.w / (view.size.y * verticalScale);

    // Each line contributes two triangles. Keep one allocation even for three
    // rings.
    constexpr int steps = 64;
    result.triangles.reserve(mode == GizmoMode::rotate ? 6 * steps : 18);

    for (int i = 0; i < 3; i++) {
        const auto u = result.basis[(i + 1) % 3] * result.radius;
        const auto v = result.basis[(i + 2) % 3] * result.radius;

        if (mode == GizmoMode::rotate) {
            const auto point = [&](int k) {
                const auto angle = glm::two_pi<f32>() * k / steps;
                return view.project(
                    pivot + u * std::cos(angle) + v * std::sin(angle)
                );
            };

            // The projected quarter-turn vectors collapse as the ring turns
            // edge-on.
            const auto a = point(0);
            const auto b = point(steps / 4);
            if (not a || not b) {
                continue;
            }
            const auto projectedArea =
                std::abs(cross2(*a - *center, *b - *center));
            constexpr auto minimumRingArea =
                minimumRingAreaRatio * handleLength * handleLength;
            if (projectedArea < minimumRingArea) {
                continue;
            }

            auto first = a;
            for (int k = 0; k < steps; k++) {
                const auto second = point(k + 1);
                if (first && second) {
                    result.line(
                        {HandleKind::ring, i}, *first, *second, strokeWidth
                    );
                }
                first = second;
            }
            continue;
        }

        if (mode == GizmoMode::move) {
            const auto a = view.project(pivot + planeInnerFraction * (u + v));
            const auto b = view.project(
                pivot + planeOuterFraction * u + planeInnerFraction * v
            );
            const auto c = view.project(pivot + planeOuterFraction * (u + v));
            const auto d = view.project(
                pivot + planeInnerFraction * u + planeOuterFraction * v
            );

            if (a && b && c && d) {
                const auto area = std::abs(cross2(*b - *a, *d - *a));
                if (area > minimumPlaneArea) {
                    result.triangle({HandleKind::plane, i}, *a, *b, *c);
                    result.triangle({HandleKind::plane, i}, *a, *c, *d);
                }
            }
        }

        const auto tip = view.project(pivot + result.basis[i] * result.radius);
        if (not tip || glm::length(*tip - *center) < minimumAxisLength) {
            continue;
        }

        const auto dir = glm::normalize(*tip - *center);
        const Vec2f side{-dir.y, dir.x};
        const GizmoHandle axis{HandleKind::axis, i};
        const auto shaftBase = *center + dir * shaftStart;
        const auto shaftEnd = *tip - dir * shaftInset;
        result.line(axis, shaftBase, shaftEnd, strokeWidth);

        if (mode == GizmoMode::move) {
            const auto base = *tip - arrowLength * dir;
            const auto wing = arrowHalfWidth * side;
            result.triangle(axis, *tip, base + wing, base - wing);
        } else {
            result.line(axis, *tip - dir * scaleTipSize, *tip, scaleTipSize);
        }
    }

    if (mode == GizmoMode::scale) {
        constexpr Vec2f halfWidth{uniformHandleSize / 2, 0};
        result.line(
            {HandleKind::uniform, 0}, *center - halfWidth, *center + halfWidth,
            uniformHandleSize
        );
    }
    return result;
}

}  // namespace sl::editor
