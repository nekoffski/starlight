#include "Scene.hh"

#include <algorithm>
#include <limits>

namespace sl {

void Scene::addDirectionalLight(DirectionalLight light) {
    m_directionalLights.push_back(
        std::make_shared<const DirectionalLight>(light)
    );
}

Result<EntityId> Scene::addModel(ModelRef model, Mat4f modelToWorld) {
    if (not model || not isFinite(modelToWorld)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene model requires a model and finite transform"
        );
    }
    if (m_lastEntity == std::numeric_limits<u64>::max()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene entity IDs exhausted"
        );
    }
    const EntityId entity{m_lastEntity + 1};
    m_instances.push_back({
        .entity = entity,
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
    if (instance == m_instances.end()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown scene entity"
        );
    }
    m_instances.erase(instance);
    return {};
}

}  // namespace sl
