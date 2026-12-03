#include "Scene.hh"

namespace sl {

PointLight PointLightComponent::atPosition(Vec3f position) const {
    return {
        .position = position,
        .color = color,
        .intensity = intensity,
        .range = range,
        .castsShadows = castsShadows,
    };
}

DirectionalLightComponent::DirectionalLightComponent(
    const DirectionalLight& light
)
    : m_light(std::make_shared<const DirectionalLight>(light)) {}

namespace details {

template <>
Result<void> validateComponent(const Transform& component) {
    if (not isFinite(component.entityToWorld)) {
        return invalidEntityOperation("Scene transform must be finite");
    }
    return {};
}

template <>
Result<void> validateComponent(const ModelComponent& component) {
    if (not component.model) {
        return invalidEntityOperation("Scene model requires a model");
    }
    return {};
}

template <>
Result<void> validateComponent(const PointLightComponent& component) {
    return component.atPosition(Vec3f{0.0f}).validate();
}

template <>
Result<void> validateComponent(const DirectionalLightComponent& component) {
    const auto light = component.light();
    if (not light) {
        return invalidEntityOperation("Missing directional light reference");
    }
    return light->validate();
}

}  // namespace details

Scene::~Scene() { m_registry->close(); }

Result<Entity> Scene::addModel(ModelRef model, Mat4f modelToWorld) {
    return m_registry->createEntity(
        ModelComponent{std::move(model)}, Transform{modelToWorld}
    );
}

Result<void> Scene::setTransform(Entity entity, Mat4f modelToWorld) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    if (not m_registry->hasComponent<ModelComponent>(entity)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown scene model entity"
        );
    }
    return entity.set(Transform{modelToWorld});
}

Result<Entity> Scene::addDirectionalLight(const DirectionalLight& light) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return Error::unexpected(r.error());
    }
    return m_registry->createEntity(DirectionalLightComponent{light});
}

Result<Entity> Scene::addPointLight(const PointLight& light) {
    Transform transform;
    transform.entityToWorld[3] = Vec4f{light.position, 1.0f};
    return m_registry->createEntity(
        transform, PointLightComponent{
                       .color = light.color,
                       .intensity = light.intensity,
                       .range = light.range,
                       .castsShadows = light.castsShadows,
                   }
    );
}

Result<void> Scene::setPointLightPosition(Entity entity, Vec3f position) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    if (not m_registry->hasComponent<PointLightComponent>(entity)) {
        return details::invalidEntityOperation("Unknown point light entity");
    }
    auto transform = entity.read<Transform>();
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    auto& translation = transform->entityToWorld[3];
    translation = Vec4f{position, translation.w};
    return entity.set(*transform);
}

}  // namespace sl
