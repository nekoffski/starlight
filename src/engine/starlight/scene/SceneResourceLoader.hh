#pragma once

#include <utility>
#include <vector>

#include "SceneResources.hh"
#include "starlight/asset/AssetGuid.hh"

namespace sl {

class AssetSystem;

// Prepare scene resources on the owning engine thread. Assets must outlive
// the loader and the references returned by its batches.
class SceneResourceLoader {
   public:
    explicit SceneResourceLoader(AssetSystem& assets, AssetLookup lookup = {})
        : m_assets(assets), m_lookup(std::move(lookup)) {}

    // Resolve against existing resources without changing them.
    Result<SceneResourceBatch> load(
        SceneResourceDescriptions descriptions, const SceneResources& existing
    ) const;

   private:
    struct CubeAssets;

    static bool validInputs(const SceneResource& resource);
    static Result<std::vector<Str>> buildOrder(
        const SceneResourceDescriptions& batch,
        const SceneResourceDescriptions& existing
    );
    Result<CubeAssets> makeCubeAssets() const;
    Result<ModelRef> makeModel(
        const SceneResource& resource, Opt<CubeAssets>& cube,
        SceneResourceBatch& batch, const SceneResources& existing
    ) const;
    static Result<ModelRef> resolveDependency(
        const Str& key, SceneResourceBatch& batch,
        const SceneResources& existing
    );
    Result<Skybox> makePanorama(const PanoramaResource& source) const;

    AssetSystem& m_assets;
    AssetLookup m_lookup;
};

}  // namespace sl
