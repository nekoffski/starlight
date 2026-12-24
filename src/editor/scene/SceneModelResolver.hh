#pragma once

#include "SceneAssetLoadContext.hh"
#include "models/ModelSource.hh"
#include "starlight/asset/AssetGuid.hh"
#include "starlight/core/Error.hh"
#include "starlight/scene/SceneResources.hh"

namespace sl::editor {

struct ModelResourceCandidate {
    Str key;
    ModelRef model;
    // Present when the resource has yet to be published in the scene.
    Opt<SceneResourceBatch> batch;
};

// Resolves editor model sources against the scene's registered resources.
// The scene session decides when to publish a candidate and edit an entity.
class SceneModelResolver final {
   public:
    explicit SceneModelResolver(const SceneAssetLoadContext& loadContext)
        : m_loadContext(loadContext) {}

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

    const SceneAssetLoadContext& m_loadContext;
};

}  // namespace sl::editor
