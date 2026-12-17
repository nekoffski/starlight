#pragma once

#include <kcore/Concepts.hh>

#include "Scene.hh"
#include "files/SceneValue.hh"

namespace sl::details {

class SceneComponentPersistence : public kc::StaticClass {
   public:
    static Result<void> restoreEntities(
        Scene& scene, AssetSystem& assets, SceneResourceDescriptions resources,
        const SceneArray& entities, const AssetLookup& lookup
    );
    static Result<SceneArray> captureEntities(const Scene& scene);
};

}  // namespace sl::details
