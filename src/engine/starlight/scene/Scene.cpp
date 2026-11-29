#include "Scene.hh"

#include <algorithm>
#include <limits>

namespace sl {

Result<EntityId> Scene::nextEntityId() const {
    if (m_lastEntity == std::numeric_limits<u64>::max()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene entity IDs exhausted"
        );
    }
    return EntityId{m_lastEntity + 1};
}

void Scene::addDirectionalLight(DirectionalLight light) {
    m_directionalLights.push_back(
        std::make_shared<const DirectionalLight>(light)
    );
}

Result<EntityId> Scene::addPointLight(PointLight light) {
    if (const auto r = light.validate(); not r) {
        return Error::unexpected(r.error());
    }

    const auto entity = nextEntityId();
    if (not entity) {
        return Error::unexpected(entity.error());
    }
    m_pointLights.push_back({.entity = *entity, .light = light});
    ++m_lastEntity;
    return entity;
}

Result<void> Scene::setPointLightPosition(EntityId entity, Vec3f position) {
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

Result<EntityId> Scene::addModel(ModelRef model, Mat4f modelToWorld) {
    if (not model || not isFinite(modelToWorld)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene model requires a model and finite transform"
        );
    }

    const auto entity = nextEntityId();
    if (not entity) {
        return Error::unexpected(entity.error());
    }
    m_instances.push_back({
        .entity = *entity,
        .model = std::move(model),
        .modelToWorld = modelToWorld,
    });
    ++m_lastEntity;
    return entity;
}

Result<void> Scene::setTransform(EntityId entity, Mat4f modelToWorld) {
    if (not isFinite(modelToWorld)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene transform must be finite"
        );
    }
    const auto instance =
        std::ranges::find(m_instances, entity, &ModelInstance::entity);
    if (instance == m_instances.end()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown scene entity"
        );
    }
    instance->modelToWorld = modelToWorld;
    return {};
}

Result<void> Scene::remove(EntityId entity) {
    const auto instance =
        std::ranges::find(m_instances, entity, &ModelInstance::entity);
    if (instance != m_instances.end()) {
        m_instances.erase(instance);
        return {};
    }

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
