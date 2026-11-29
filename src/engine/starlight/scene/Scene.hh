#pragma once

#include <span>
#include <vector>

#include "starlight/asset/Model.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"

namespace sl {

using EntityId = Tag<u64>;

struct ModelInstance {
    EntityId entity;
    ModelRef model;
    Mat4f modelToWorld{1.0f};
};

struct PointLightInstance {
    EntityId entity;
    PointLight light;
};

class Scene {
   public:
    Result<EntityId> addModel(ModelRef model, Mat4f modelToWorld = Mat4f{1.0f});
    Result<void> setTransform(EntityId entity, Mat4f modelToWorld);
    Result<void> remove(EntityId entity);

    std::vector<ModelInstance> modelInstances() const { return m_instances; }

    void addDirectionalLight(DirectionalLight light);
    std::span<const DirectionalLightRef> directionalLights() const {
        return m_directionalLights;
    }

    Result<EntityId> addPointLight(PointLight light);
    Result<void> setPointLightPosition(EntityId entity, Vec3f position);
    std::span<const PointLightInstance> pointLights() const {
        return m_pointLights;
    }

   private:
    Result<EntityId> nextEntityId() const;

    std::vector<ModelInstance> m_instances;
    std::vector<DirectionalLightRef> m_directionalLights;
    std::vector<PointLightInstance> m_pointLights;
    // Zero is invalid. IDs are scene-local and never reused after removal.
    u64 m_lastEntity{0};
};

}  // namespace sl
