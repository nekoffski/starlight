#include "GeometryBounds.hh"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "IndexedPositions.hh"

namespace sl {

namespace {

template <typename Visit>
Result<BoundingBox> calculateBounds(const GeometryData& data, Visit visit) {
    const auto& layout = data.vertexLayout;
    if (const auto valid = validateVertexLayout(layout); not valid) {
        return Error::unexpected(valid.error());
    }

    const auto positionAttribute =
        std::ranges::find(layout.attributes, 0u, &VertexAttribute::location);
    if (positionAttribute == layout.attributes.end() ||
        (positionAttribute->type != ValueType::f32_3x1 &&
         positionAttribute->type != ValueType::f32_2x1)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Geometry bounds require 2D or 3D float positions at location zero"
        );
    }

    const bool validBytes =
        data.vertexData.size() == u64(data.vertexCount) * layout.stride &&
        data.indexData.size() == u64(data.indexCount) * sizeof(u32);
    if (not validBytes) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Geometry byte counts do not match its layout and counts"
        );
    }

    const size_t positionBytes = positionAttribute->type == ValueType::f32_3x1
                                     ? 3 * sizeof(f32)
                                     : 2 * sizeof(f32);
    BoundingBox bounds;
    for (u32 i = 0; i < data.indexCount; ++i) {
        u32 index;
        std::memcpy(
            &index, data.indexData.data() + size_t(i) * sizeof(index),
            sizeof(index)
        );
        if (index >= data.vertexCount) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Geometry index exceeds vertex count"
            );
        }

        Vec3f point{0};
        std::memcpy(
            &point.x,
            data.vertexData.data() + size_t(index) * layout.stride +
                positionAttribute->offset,
            positionBytes
        );
        if (not isFinite(point)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Geometry position must be finite"
            );
        }
        visit(index, point);
        bounds = bounds.united({point, point});
    }
    return bounds;
}

}  // namespace

Result<BoundingBox> GeometryBounds::calculate(const GeometryData& data) {
    return calculateBounds(data, [](u32, Vec3f) {});
}

Result<IndexedPositions> IndexedPositions::create(const GeometryData& data) {
    const auto range = IndexRange::resolve(
        data.topology, data.indexCount, IndexRange{0, data.indexCount}
    );
    if (not range) {
        return Error::unexpected(range.error());
    }

    IndexedPositions result;
    result.m_topology = data.topology;
    const auto box = calculateBounds(data, [&](u32 index, Vec3f point) {
        // Allocate only after validating the byte counts and the first
        // reference.
        if (result.m_indices.empty()) {
            result.m_positions.resize(data.vertexCount);
            result.m_indices.reserve(data.indexCount);
        }
        result.m_positions[index] = point;
        result.m_indices.push_back(index);
    });
    if (not box) {
        return Error::unexpected(box.error());
    }
    result.m_bounds = *box;
    return result;
}

}  // namespace sl
