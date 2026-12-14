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
    explicit SceneSerializer(AssetSystem& assets) : m_assets(assets) {}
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
};
}  // namespace sl
