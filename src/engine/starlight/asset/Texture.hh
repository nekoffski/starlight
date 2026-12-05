#pragma once

#include "Asset.hh"
#include "starlight/renderer/RendererProxy.hh"

namespace sl {

class TextureAsset : public AssetRecord<TextureHandle> {
   public:
    Result<void> replace(const TextureUploadData& data);
    // Set during initialization, before the store returns a reference.
    TextureShape shape() const { return m_shape; }

   private:
    template <typename, typename>
    friend class AssetStore;

    explicit TextureAsset(RendererProxy proxy);
    Result<void> initialize(const TextureUploadData& data);

    RendererProxy m_proxy;
    TextureShape m_shape{TextureShape::texture2D};
};

class TextureRef : public AssetRef<TextureAsset> {
   public:
    TextureRef() = default;

    Result<void> replace(const TextureUploadData& data);
    // A worker may read this through a synchronized, stable reference.
    bool isCube() const {
        return m_record && m_record->shape() == TextureShape::cube;
    }

   private:
    template <typename, typename>
    friend class AssetStore;

    explicit TextureRef(std::shared_ptr<TextureAsset> record) noexcept
        : AssetRef(std::move(record)) {}
};

Result<TextureUploadData> makeCheckerboard(u32 size, u32 cellSize);

}  // namespace sl
