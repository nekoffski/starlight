#pragma once

#include <kcore/Concepts.hh>

#include "ecs/Registry.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/BoundingBox.hh"

namespace sl {

class EntityBounds : public kc::StaticClass {
   public:
    // An entity without the required components has an empty box.
    static Result<BoundingBox> localBox(EntityView entity);
    static Result<BoundingBox> worldBox(EntityView entity);
};

}  // namespace sl
