#pragma once

#include <kcore/Concepts.hh>
#include <memory>
#include <utility>
#include <variant>

#include "SceneComponents.hh"
#include "SceneResources.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"

namespace sl {

enum class DisplacedEnvironment { retain, retireUnusedProjectPanorama };

struct PreparedEnvironment {
    Str key;
    SceneResourceBatch batch;
};

using EnvironmentTarget =
    std::variant<ClearBackground, Str, PreparedEnvironment>;
using SceneBackground = std::variant<ClearBackground, Skybox>;

class Scene : public kc::NonCopyable, public kc::NonMovable {
   public:
    ~Scene();
    bool isOnEngineThread() const { return m_registry->isOnEngineThread(); }

    // Publish a ready batch together. Existing entries and attachment
    // dependencies must agree with the scene.
    Result<void> addResources(SceneResourceBatch batch);
    const SceneResources& resources() const;

    // Returns false if an entity or attachment still references this resource.
    Result<bool> removeUnusedModelResource(const Str& key);

    Result<Entity> createEntity() { return m_registry->createEntity(); }

    template <details::Component... Types>
    auto entitiesWith(this auto& self) {
        return std::forward_like<decltype(self)>(*self.m_registry)
            .template entitiesWith<Types...>();
    }

    Result<Entity> addModel(ModelRef model, Mat4f modelToWorld = Mat4f{1.0f});

    Result<Entity> addDirectionalLight(const DirectionalLight& light);

    Result<Entity> addPointLight(const PointLight& light);

    Result<Entity> addRectLight(const RectLight& light);

    Result<bool> replaceEnvironment(
        EnvironmentTarget target, DisplacedEnvironment displaced
    );

    Result<void> setSkybox(const Skybox& skybox);
    Result<void> clearSkybox();
    const SceneBackground& background() const;

    Result<void> setDiffuseIrradiance(const DiffuseIrradiance& irradiance);
    Result<void> clearDiffuseIrradiance();
    // Borrow valid until the next environment or lighting mutation.
    const DiffuseIrradiance& diffuseIrradiance() const;
    bool usesPanoramaLighting() const;

    // Independent of the background. Supply a GGX-filtered cube and a linear
    // clamp sampler. The scene retains both until replacement or clear.
    Result<void> setSpecularEnvironment(
        const TextureRef& texture, const SamplerRef& sampler
    );
    Result<void> clearSpecularEnvironment();
    // The returned selection keeps the assets alive across scene edits.
    Opt<SpecularEnvironmentAssets> specularEnvironment() const;

   private:
    struct PanoramaLighting {
        Str key;
    };
    using Lighting = std::variant<DiffuseIrradiance, PanoramaLighting>;

    std::shared_ptr<details::Registry> m_registry{details::Registry::create()};
    SceneResources m_resources;
    SceneBackground m_background;
    Lighting m_lighting;
    Opt<SpecularEnvironmentAssets> m_specularEnvironment;
};

}  // namespace sl
