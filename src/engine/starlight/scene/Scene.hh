#pragma once

#include <kcore/Concepts.hh>
#include <memory>
#include <utility>

#include "ecs/Registry.hh"
#include "starlight/asset/Model.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"
#include "starlight/renderer/sky/Background.hh"

namespace sl {

struct Skybox {
    TextureRef texture;
    SamplerRef sampler;
    ShaderRef shader;
    GeometryRef fullscreenTriangle;

    Result<SkyboxBackground> snapshot() const;
};

using SceneBackground = std::variant<ClearBackground, Skybox>;

struct Transform {
    Mat4f entityToWorld{1.0f};
};

struct ModelComponent {
    ModelRef model;
};

struct PointLightComponent {
    Vec3f color{1.0f};
    f32 intensity{1.0f};
    f32 range{1.0f};
    bool castsShadows{true};

    PointLight atPosition(Vec3f position) const;
};

class DirectionalLightComponent {
   public:
    explicit DirectionalLightComponent(const DirectionalLight& light);

    DirectionalLightRef light() const { return m_light; }

   private:
    DirectionalLightRef m_light;
};

template <>
Result<void> details::validateComponent(const Transform& component);
template <>
Result<void> details::validateComponent(const ModelComponent& component);
template <>
Result<void> details::validateComponent(const PointLightComponent& component);
template <>
Result<void> details::validateComponent(
    const DirectionalLightComponent& component
);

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
    SceneBackground m_background;
    DiffuseIrradiance m_diffuseIrradiance;
};

}  // namespace sl
