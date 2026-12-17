#pragma once

#include <kcore/Concepts.hh>
#include <memory>
#include <utility>

#include "SceneComponents.hh"
#include "SceneResources.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"

namespace sl {

using SceneBackground = std::variant<ClearBackground, Skybox>;

class Scene : public kc::NonCopyable, public kc::NonMovable {
   public:
    ~Scene();

    // Publish the entire batch together once all dependencies are ready.
    Result<void> addResources(
        AssetSystem& assets, SceneResourceDescriptions descriptions,
        const AssetLookup& lookup = {}
    );
    const SceneResources& resources() const;

    Result<Entity> createEntity() { return m_registry->createEntity(); }

    template <details::Component... Types>
    auto entitiesWith(this auto& self) {
        return std::forward_like<decltype(self)>(*self.m_registry)
            .template entitiesWith<Types...>();
    }

    Result<Entity> addModel(ModelRef model, Mat4f modelToWorld = Mat4f{1.0f});
    Result<void> setTransform(Entity entity, Mat4f modelToWorld);

    Result<Entity> addDirectionalLight(const DirectionalLight& light);

    Result<Entity> addPointLight(const PointLight& light);
    Result<void> setPointLightPosition(Entity entity, Vec3f position);

    Result<void> setSkybox(const Skybox& skybox);
    Result<void> clearSkybox();
    const SceneBackground& background() const;

    Result<void> setDiffuseIrradiance(const DiffuseIrradiance& irradiance);
    Result<void> clearDiffuseIrradiance();
    const DiffuseIrradiance& diffuseIrradiance() const;

   private:
    std::shared_ptr<details::Registry> m_registry{details::Registry::create()};
    SceneResources m_resources;
    SceneBackground m_background;
    DiffuseIrradiance m_diffuseIrradiance;
};

}  // namespace sl
