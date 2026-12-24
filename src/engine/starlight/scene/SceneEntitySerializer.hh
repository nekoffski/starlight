#pragma once

#include <kcore/Concepts.hh>

#include "SceneResources.hh"
#include "files/SceneValue.hh"
#include "starlight/core/Error.hh"

namespace sl {
class Scene;
class SceneResourceLoader;
}  // namespace sl

namespace sl::details {

class SceneEntitySerializer : public kc::StaticClass {
   public:
    static Result<void> restore(
        Scene& scene, const SceneResourceLoader* loader,
        SceneResourceDescriptions resources, const SceneArray& entities,
        i64 version
    );
    static Result<SceneArray> capture(const Scene& scene);
};

}  // namespace sl::details
