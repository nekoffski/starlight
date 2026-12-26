#include "IndexedPositions.hh"

namespace sl {
namespace {

// Two-sided Möller–Trumbore. Keep the segment unnormalized so the
// fraction remains comparable across instances and box hits.
Opt<f64> triangleFraction(const Segment3f& segment, Vec3d a, Vec3d b, Vec3d c) {
    const auto direction = Vec3d(segment.end) - Vec3d(segment.start);
    const auto ab = b - a;
    const auto ac = c - a;
    const auto p = glm::cross(direction, ac);
    const auto determinant = glm::dot(ab, p);
    if (determinant == 0) {
        return {};
    }

    const auto offset = Vec3d(segment.start) - a;
    const auto u = glm::dot(offset, p) / determinant;
    if (u < 0 || u > 1) {
        return {};
    }
    const auto q = glm::cross(offset, ab);
    const auto v = glm::dot(direction, q) / determinant;
    if (v < 0 || u + v > 1) {
        return {};
    }
    const auto fraction = glm::dot(ac, q) / determinant;
    if (fraction < 0 || fraction >= 1) {
        return {};
    }
    return fraction;
}

}  // namespace

Result<TriangleQuery> IndexedPositions::prepareQuery(
    const Segment3f& segment, const Mat4f& localToWorld, IndexRange indices
) const& {
    if (m_topology != PrimitiveTopology::triangles) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Triangle queries require triangle geometry"
        );
    }
    if (not segment.valid()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid triangle query segment"
        );
    }
    const auto range = IndexRange::resolve(m_topology, indexCount(), indices);
    if (not range) {
        return Error::unexpected(range.error());
    }

    const auto worldBounds = m_bounds.transformed(localToWorld);
    if (not worldBounds) {
        return Error::unexpected(worldBounds.error());
    }
    const TriangleQuery::Inputs inputs{
        .positions = m_positions,
        .indices = m_indices,
        .range = *range,
        .localToWorld = localToWorld,
        .segment = segment,
        .worldBounds = *worldBounds,
    };
    return TriangleQuery{inputs};
}

Opt<TriangleHit> TriangleQuery::closestHit() const {
    const auto& segment = m_inputs.segment;
    const auto& range = m_inputs.range;
    if (not m_inputs.worldBounds.raycast(segment)) {
        return {};
    }
    const auto worldPoint = [&](u32 i) {
        const auto index = m_inputs.indices[i];
        const Vec4f localPoint{m_inputs.positions[index], 1};
        return Vec3f{m_inputs.localToWorld * localPoint};
    };

    Opt<TriangleHit> closest;
    const auto end = range.firstIndex + range.indexCount;
    for (u32 i = range.firstIndex; i < end; i += 3) {
        const auto fraction = triangleFraction(
            segment, worldPoint(i), worldPoint(i + 1), worldPoint(i + 2)
        );
        if (not fraction) {
            continue;
        }
        const auto depth = f32(*fraction);
        if (depth < 1 && (not closest || depth < closest->fraction)) {
            closest = TriangleHit{.fraction = depth, .firstIndex = i};
        }
    }
    return closest;
}

}  // namespace sl
