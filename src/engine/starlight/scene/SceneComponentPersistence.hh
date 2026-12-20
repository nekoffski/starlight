#pragma once

#include <kcore/Concepts.hh>

#include "Scene.hh"
#include "SceneResourceLoader.hh"
#include "files/SceneValue.hh"

namespace sl::details {

class SceneComponentPersistence : public kc::StaticClass {
   public:
    static Result<void> restoreEntities(
        Scene& scene, const SceneResourceLoader* loader,
        SceneResourceDescriptions resources, const SceneArray& entities,
        i64 version
    );
    static Result<SceneArray> captureEntities(const Scene& scene);
};

}  // namespace sl::details
