#pragma once

#include <expected>
#include <kcore/io/FileSystem.hh>
#include <memory>
#include <thread>
#include <utility>

#include "Scene.hh"
#include "SceneResourceLoader.hh"
#include "files/SceneWriteMode.hh"

namespace sl {

namespace details {
struct SceneValue;
}

// Loading runs on the owning engine thread and publishes a new scene only
// after resources are ready. Assets must outlive the loader and loaded scenes.
class SceneSerializer {
   public:
    SceneSerializer() = default;

    // Captures borrowed by the lookup must remain valid while loading.
    explicit SceneSerializer(AssetSystem& assets, AssetLookup lookup = {})
        : m_loader(std::in_place, assets, std::move(lookup)) {}

    Result<std::unique_ptr<Scene>> load(const kc::Path& path) const;

    // Saving requires only access to the scene on its owning engine thread.
    static Result<void> save(
        const Scene& scene, const kc::Path& path,
        SceneWriteMode mode = SceneWriteMode::replace
    );

   private:
    Result<std::unique_ptr<Scene>> restore(
        const details::SceneValue& value
    ) const;
    static Result<details::SceneValue> capture(const Scene& scene);
    static std::unexpected<Error> fileError(
        const kc::Path& path, const Error& error
    );

    bool isOnEngineThread() const;

    std::thread::id m_thread{std::this_thread::get_id()};
    Opt<SceneResourceLoader> m_loader;
};

}  // namespace sl
