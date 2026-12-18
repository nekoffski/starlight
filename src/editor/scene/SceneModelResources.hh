#pragma once

#include "models/ModelSource.hh"
#include "starlight/asset/AssetGuid.hh"
#include "starlight/core/Error.hh"
#include "starlight/scene/SceneResources.hh"

namespace sl {

class AssetSystem;

}  // namespace sl

namespace sl::editor {

struct SceneModelLoading {
    AssetSystem& assets;
    AssetLookup lookup;
    Str modelShaderPath;
};

struct ModelResourceCandidate {
    Str key;
    ModelRef model;
    // Present when the resource has yet to be published in the scene.
    Opt<SceneResourceBatch> batch;
};

// Resolves editor model sources against the scene's registered resources.
// The scene session decides when to publish a candidate and edit an entity.
class SceneModelResources final {
   public:
    explicit SceneModelResources(SceneModelLoading loading);

    Result<ModelResourceCandidate> prepare(
        const ModelSource& source, const SceneResources& resources
    ) const;
    static Opt<ModelSource> sourceFor(
        const SceneResources& resources, const ModelRef& model
    );

   private:
    struct Description {
        SceneResource resource;
        Str keyPrefix;
    };

    Result<Description> describe(const ModelSource& source) const;
    static Opt<ModelRef> findModel(
        const SceneResources& resources, const SceneResource& description
    );
    static Str newKey(const SceneResources& resources, const Str& prefix);

    SceneModelLoading m_loading;
};

}  // namespace sl::editor
