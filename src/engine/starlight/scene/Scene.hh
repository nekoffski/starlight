#pragma once

#include "starlight/asset/Model.hh"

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

   private:
    std::vector<ModelInstance> m_instances;
    // Zero is invalid. IDs are scene-local and never reused after removal.
    u64 m_lastEntity{0};
};

}  // namespace sl
