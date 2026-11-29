#pragma once

#include <span>
#include <vector>

#include "starlight/asset/Model.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"

namespace sl {

using EntityId = Tag<u64>;

struct ModelInstance {
    EntityId entity;
    ModelRef model;
    Mat4f modelToWorld{1.0f};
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

   private:
    std::vector<ModelInstance> m_instances;
    std::vector<DirectionalLightRef> m_directionalLights;
    // Zero is invalid. IDs are scene-local and never reused after removal.
    u64 m_lastEntity{0};
};

}  // namespace sl
