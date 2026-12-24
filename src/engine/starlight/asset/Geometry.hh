#pragma once

#include "Asset.hh"
#include "starlight/geometry/GeometryData.hh"
#include "starlight/math/BoundingBox.hh"
#include "starlight/renderer/RendererProxy.hh"

namespace sl {

class GeometryAsset : public AssetRecord<PrimitiveHandle> {
   public:
    Result<BoundingBox> bounds() const {
        if (const auto ready = handle(); not ready) {
            return Error::unexpected(ready.error());
        }
        return m_bounds;
    }

   private:
    template <typename, typename>
    friend class AssetStore;

    explicit GeometryAsset(RendererProxy proxy);
    Result<void> initialize(const GeometryData& data);

    RendererProxy m_proxy;
    BoundingBox m_bounds;
};

class GeometryRef : public AssetRef<GeometryAsset> {
   public:
    GeometryRef() = default;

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
