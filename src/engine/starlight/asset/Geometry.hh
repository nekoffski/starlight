#pragma once

#include "Asset.hh"
#include "starlight/geometry/GeometryData.hh"
#include "starlight/geometry/IndexedPositions.hh"
#include "starlight/math/BoundingBox.hh"
#include "starlight/renderer/RendererProxy.hh"

namespace sl {

class GeometryAsset : public AssetRecord<PrimitiveHandle> {
   public:
    Result<BoundingBox> bounds() const {
        if (const auto ready = handle(); not ready) {
            return Error::unexpected(ready.error());
        }
        return m_positions.bounds();
    }

   private:
    template <typename, typename>
    friend class AssetStore;

    friend class GeometryRef;

    explicit GeometryAsset(RendererProxy proxy);
    Result<void> initialize(const GeometryData& data);

    RendererProxy m_proxy;
    IndexedPositions m_positions;
};

class GeometryRef : public AssetRef<GeometryAsset> {
   public:
    GeometryRef() = default;

    // The returned query borrows positions until the final geometry reference
    // is released.
    Result<TriangleQuery> prepareQuery(
        const Segment3f& segment, const Mat4f& localToWorld
    ) const;
    Result<TriangleQuery> prepareQuery(
        const Segment3f& segment, const Mat4f& localToWorld, IndexRange indices
    ) const;

    Result<BoundingBox> bounds() const {
        if (not m_record) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Empty geometry reference"
            );
        }
        return m_record->bounds();
    }

   private:
    template <typename, typename>
    friend class AssetStore;

    explicit GeometryRef(std::shared_ptr<GeometryAsset> record) noexcept
        : AssetRef(std::move(record)) {}
};

}  // namespace sl
