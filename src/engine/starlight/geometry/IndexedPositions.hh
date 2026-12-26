#pragma once

#include <span>
#include <vector>

#include "GeometryData.hh"
#include "starlight/math/BoundingBox.hh"
#include "starlight/math/Segment3f.hh"

namespace sl {

struct TriangleHit {
    f32 fraction;
    u32 firstIndex;
};

// Borrows the immutable geometry for a synchronous intersection query.
class TriangleQuery {
   public:
    Opt<TriangleHit> closestHit() const;

   private:
    friend class IndexedPositions;
    struct Inputs {
        std::span<const Vec3f> positions;
        std::span<const u32> indices;
        IndexRange range;
        Mat4f localToWorld;
        Segment3f segment;
        BoundingBox worldBounds;
    };

    explicit constexpr TriangleQuery(const Inputs& inputs) : m_inputs(inputs) {}

    Inputs m_inputs;
};

class IndexedPositions {
   public:
    constexpr IndexedPositions() = default;
    static Result<IndexedPositions> create(const GeometryData& data);
    constexpr u32 indexCount() const { return u32(m_indices.size()); }
    constexpr const BoundingBox& bounds() const { return m_bounds; }

    Result<TriangleQuery> prepareQuery(
        const Segment3f& segment, const Mat4f& localToWorld
    ) const& {
        return prepareQuery(segment, localToWorld, IndexRange{0, indexCount()});
    }
    Result<TriangleQuery> prepareQuery(
        const Segment3f& segment, const Mat4f& localToWorld, IndexRange indices
    ) const&;

   private:
    PrimitiveTopology m_topology{PrimitiveTopology::triangles};
    BoundingBox m_bounds;
    std::vector<Vec3f> m_positions;
    std::vector<u32> m_indices;
};

}  // namespace sl
