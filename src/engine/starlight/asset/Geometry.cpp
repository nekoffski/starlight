#include "Geometry.hh"

namespace sl {

GeometryAsset::GeometryAsset(RendererProxy proxy) : m_proxy(std::move(proxy)) {}

Result<void> GeometryAsset::initialize(const GeometryData& data) {
    auto positions = IndexedPositions::create(data);
    if (not positions) {
        return Error::unexpected(positions.error());
    }

    auto future = m_proxy.createPrimitiveAsync(data);
    if (not future) {
        return Error::unexpected(future.error());
    }

    m_positions = std::move(*positions);
    adoptCreationFuture(std::move(*future));
    return {};
}

Result<TriangleQuery> GeometryRef::prepareQuery(
    const Segment3f& segment, const Mat4f& localToWorld
) const {
    if (not m_record) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Empty geometry reference"
        );
    }
    return prepareQuery(
        segment, localToWorld, IndexRange{0, m_record->m_positions.indexCount()}
    );
}

Result<TriangleQuery> GeometryRef::prepareQuery(
    const Segment3f& segment, const Mat4f& localToWorld, IndexRange indices
) const {
    if (const auto ready = handle(); not ready) {
        return Error::unexpected(ready.error());
    }
    return m_record->m_positions.prepareQuery(segment, localToWorld, indices);
}

}  // namespace sl
