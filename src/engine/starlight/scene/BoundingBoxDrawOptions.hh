#pragma once

#include "ecs/Registry.hh"
#include "starlight/core/Core.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

struct BoundingBoxDrawOptions {
    PrimitiveHandle primitive;
    ShaderHandle shader;
    Opt<EntityView> selected;
    Vec4f color{0.6f, 0.8f, 1.0f, 1.0f};
    Vec4f selectedColor{1.0f, 0.7f, 0.3f, 1.0f};
};

}  // namespace sl
