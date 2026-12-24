#include "Geometry.hh"

#include "starlight/geometry/GeometryBounds.hh"

namespace sl {

GeometryAsset::GeometryAsset(RendererProxy proxy) : m_proxy(std::move(proxy)) {}

Result<void> GeometryAsset::initialize(const GeometryData& data) {
    const auto bounds = GeometryBounds::calculate(data);
    if (not bounds) {
        return Error::unexpected(bounds.error());
    }

    auto future = m_proxy.createPrimitiveAsync(data);
    if (not future) {
        return Error::unexpected(future.error());
    }

    m_bounds = *bounds;
    adoptCreationFuture(std::move(*future));
    return {};
}

}  // namespace sl
