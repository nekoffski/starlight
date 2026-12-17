#pragma once

#include <kcore/io/FileSystem.hh>

#include "Scene.hh"

namespace sl {

namespace details {
struct SceneValue;
}

// Use on the owning engine thread. Assets must outlive the serializer and
// any loaded scenes. Loading publishes a new scene only after resources are
// ready.
class SceneSerializer {
   public:
    // Captures borrowed by the lookup must remain valid while loading.
    explicit SceneSerializer(AssetSystem& assets, AssetLookup lookup = {})
        : m_assets(assets), m_lookup(std::move(lookup)) {}
    Result<std::unique_ptr<Scene>> load(const kc::Path& path) const;
    Result<void> save(const Scene& scene, const kc::Path& path) const;

   private:
    Result<std::unique_ptr<Scene>> restore(
        const details::SceneValue& value
    ) const;
    static Result<details::SceneValue> capture(const Scene& scene);
    static std::unexpected<Error> fileError(
        const kc::Path& path, const Error& error
    );

    AssetSystem& m_assets;
    AssetLookup m_lookup;
};
}  // namespace sl
