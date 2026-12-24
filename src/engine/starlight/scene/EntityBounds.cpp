#include "EntityBounds.hh"

#include <variant>

#include "SceneComponents.hh"

namespace sl {

Result<BoundingBox> EntityBounds::localBox(EntityView entity) {
    const auto component = entity.find<BoundingBoxComponent>();
    if (not component) {
        return Error::unexpected(component.error());
    }
    if (not *component) {
        return BoundingBox{};
    }

    if (const auto* custom = std::get_if<CustomBounds>(&(*component)->source)) {
        return BoundingBox::fromCenter(custom->center, custom->halfExtents);
    }

    const auto model = entity.find<ModelComponent>();
    if (not model) {
        return Error::unexpected(model.error());
    }
    return *model ? (*model)->model->bounds() : BoundingBox{};
}

Result<BoundingBox> EntityBounds::worldBox(EntityView entity) {
    const auto bounds = localBox(entity);
    const auto transform = entity.find<Transform>();
    if (not bounds) {
        return Error::unexpected(bounds.error());
    }
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    if (not *transform) {
        return BoundingBox{};
    }
    return bounds->transformed((*transform)->entityToWorld());
}

}  // namespace sl
