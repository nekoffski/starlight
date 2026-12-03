#include "Scene.hh"

#include <algorithm>

namespace sl {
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

}  // namespace details

Scene::~Scene() { m_registry->expectEngineThread(); }

void Scene::addDirectionalLight(DirectionalLight light) {
    m_registry->expectEngineThread();
    m_directionalLights.push_back(
        std::make_shared<const DirectionalLight>(light)
    );
}

Result<EntityId> Scene::addPointLight(PointLight light) {
    m_registry->expectEngineThread();
    if (const auto r = light.validate(); not r) {
        return Error::unexpected(r.error());
    }

    const auto id = m_registry->reserveId();
    if (not id) {
        return Error::unexpected(id.error());
    }
    const EntityId entity{*id};
    m_pointLights.push_back({.entity = entity, .light = light});
    return entity;
}

Result<void> Scene::setPointLightPosition(EntityId entity, Vec3f position) {
    m_registry->expectEngineThread();
    const auto instance =
        std::ranges::find(m_pointLights, entity, &PointLightInstance::entity);
    if (instance == m_pointLights.end()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown point light entity"
        );
    }

    auto light = instance->light;
    light.position = position;
    if (const auto r = light.validate(); not r) {
        return r;
    }
    instance->light = light;
    return {};
}

Result<Entity> Scene::addModel(ModelRef model, Mat4f modelToWorld) {
    return m_registry->createEntity(
        ModelComponent{std::move(model)}, Transform{modelToWorld}
    );
}

Result<void> Scene::setTransform(Entity entity, Mat4f modelToWorld) {
    if (not m_registry->hasComponent<ModelComponent>(entity)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown scene model entity"
        );
    }
    return entity.set(Transform{modelToWorld});
}

Result<void> Scene::remove(EntityId entity) {
    m_registry->expectEngineThread();
    const auto light =
        std::ranges::find(m_pointLights, entity, &PointLightInstance::entity);
    if (light != m_pointLights.end()) {
        m_pointLights.erase(light);
        return {};
    }

    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Unknown scene entity"
    );
}

}  // namespace sl
