#pragma once

#include <kcore/Concepts.hh>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "ecs/Registry.hh"
#include "starlight/asset/Model.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"

namespace sl {

struct Transform {
    Mat4f entityToWorld{1.0f};
};

struct ModelComponent {
    ModelRef model;
};

template <>
Result<void> details::validateComponent(const Transform& component);
template <>
Result<void> details::validateComponent(const ModelComponent& component);

using EntityId = Tag<u64>;

struct PointLightInstance {
    EntityId entity;
    PointLight light;
};

class Scene : public kc::NonCopyable, public kc::NonMovable {
   public:
    ~Scene();

    Result<Entity> createEntity() { return m_registry->createEntity(); }

    template <details::Component... Types>
    auto entitiesWith(this auto& self) {
        return std::forward_like<decltype(self)>(*self.m_registry)
            .template entitiesWith<Types...>();
    }

    Result<Entity> addModel(ModelRef model, Mat4f modelToWorld = Mat4f{1.0f});
    Result<void> setTransform(Entity entity, Mat4f modelToWorld);

    void addDirectionalLight(DirectionalLight light);
    std::span<const DirectionalLightRef> directionalLights() const {
        m_registry->expectEngineThread();
        return m_directionalLights;
    }

    Result<EntityId> addPointLight(PointLight light);
    Result<void> setPointLightPosition(EntityId entity, Vec3f position);
    Result<void> remove(EntityId entity);
    std::span<const PointLightInstance> pointLights() const {
        m_registry->expectEngineThread();
        return m_pointLights;
    }

   private:
    std::shared_ptr<details::Registry> m_registry{details::Registry::create()};
    std::vector<DirectionalLightRef> m_directionalLights;
    std::vector<PointLightInstance> m_pointLights;
};

}  // namespace sl
