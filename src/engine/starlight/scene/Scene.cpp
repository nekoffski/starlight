#include "Scene.hh"

namespace sl {

Scene::~Scene() { m_registry->close(); }

Result<void> Scene::addResources(SceneResourceBatch batch) {
    if (auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    return m_resources.add(std::move(batch));
}

const SceneResources& Scene::resources() const {
    m_registry->expectEngineThread();
    return m_resources;
}

Result<bool> Scene::removeUnusedModelResource(const Str& key) {
    if (auto result = m_registry->checkWrite(); not result) {
        return Error::unexpected(result.error());
    }
    const auto model = m_resources.model(key);
    if (not model) {
        return Error::unexpected(model.error());
    }

    for (const auto& entity : entitiesWith<ModelComponent>()) {
        if (entity.get<ModelComponent>().model == *model) {
            return false;
        }
    }

    return m_resources.removeUnreferencedModel(key);
}

Result<Entity> Scene::addModel(ModelRef model, Mat4f modelToWorld) {
    return m_registry->createEntity(
        ModelComponent{std::move(model)}, Transform{modelToWorld}
    );
}

Result<Entity> Scene::addDirectionalLight(const DirectionalLight& light) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return Error::unexpected(r.error());
    }
    return m_registry->createEntity(DirectionalLightComponent{light});
}

Result<Entity> Scene::addPointLight(const PointLight& light) {
    auto matrix = Mat4f{1.0f};
    matrix[3] = Vec4f{light.position, 1.0f};
    return m_registry->createEntity(
        Transform{matrix}, PointLightComponent{
                               .color = light.color,
                               .intensity = light.intensity,
                               .range = light.range,
                               .castsShadows = light.castsShadows,
                               .cone = light.cone,
                           }
    );
}

Result<Entity> Scene::addRectLight(const RectLight& light) {
    auto matrix = Mat4f{1.0f};
    matrix[3] = Vec4f{light.center, 1.0f};
    const RectLightComponent emitter{
        .halfWidth = light.halfWidth,
        .halfHeight = light.halfHeight,
        .radiance = light.radiance,
        .range = light.range,
    };
    return m_registry->createEntity(Transform{matrix}, emitter);
}

Result<bool> Scene::replaceEnvironment(
    EnvironmentTarget target, DisplacedEnvironment displaced
) {
    if (const auto writable = m_registry->checkWrite(); not writable) {
        return Error::unexpected(writable.error());
    }

    Opt<Str> displacedKey;
    if (const auto* current = std::get_if<Skybox>(&m_background)) {
        displacedKey = m_resources.projectPanoramaKeyFor(*current);
    }

    auto* prepared = std::get_if<PreparedEnvironment>(&target);
    const auto* key = prepared ? &prepared->key : std::get_if<Str>(&target);
    SceneBackground background = ClearBackground{};
    Lighting lighting = DiffuseIrradiance{};
    if (key) {
        const auto environment =
            prepared
                ? SceneResources::preparedEnvironment(prepared->batch, *key)
                : m_resources.environment(*key);
        if (not environment) {
            return Error::unexpected(environment.error());
        }
        if (not prepared) {
            if (auto valid = (*environment)->validate(); not valid) {
                return Error::unexpected(valid.error());
            }
            if (usesPanoramaLighting() &&
                std::get<PanoramaLighting>(m_lighting).key == *key) {
                return false;
            }
        }
        background = (*environment)->skybox;
        lighting = PanoramaLighting{*key};
    } else {
        if (std::holds_alternative<ClearBackground>(m_background)) {
            return false;
        }
        if (const auto* independent =
                std::get_if<DiffuseIrradiance>(&m_lighting)) {
            lighting = *independent;
        }
    }

    const bool retire =
        displaced == DisplacedEnvironment::retireUnusedProjectPanorama &&
        displacedKey && (not key || *displacedKey != *key);
    if (prepared) {
        if (auto added = m_resources.add(std::move(prepared->batch));
            not added) {
            return Error::unexpected(added.error());
        }
    }
    m_background = std::move(background);
    m_lighting = std::move(lighting);
    if (retire) {
        m_resources.removePanorama(*displacedKey);
    }
    return true;
}

Result<void> Scene::setSkybox(const Skybox& skybox) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    const auto background = skybox.snapshot();
    if (not background) {
        return Error::unexpected(background.error());
    }
    if (const auto* current = std::get_if<Skybox>(&m_background);
        current && *current == skybox) {
        return {};
    }
    if (usesPanoramaLighting()) {
        auto independent = diffuseIrradiance();
        m_lighting = independent;
    }
    m_background = skybox;
    return {};
}

Result<void> Scene::clearSkybox() {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    if (usesPanoramaLighting()) {
        auto independent = diffuseIrradiance();
        m_lighting = independent;
    }
    m_background = ClearBackground{};
    return {};
}

const SceneBackground& Scene::background() const {
    m_registry->expectEngineThread();
    return m_background;
}

Result<void> Scene::setDiffuseIrradiance(const DiffuseIrradiance& irradiance) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    if (const auto r = irradiance.validate(); not r) {
        return r;
    }
    m_lighting = irradiance;
    return {};
}

Result<void> Scene::clearDiffuseIrradiance() {
    return setDiffuseIrradiance({});
}

const DiffuseIrradiance& Scene::diffuseIrradiance() const {
    m_registry->expectEngineThread();
    if (const auto* independent = std::get_if<DiffuseIrradiance>(&m_lighting)) {
        return *independent;
    }
    const auto environment =
        m_resources.environment(std::get<PanoramaLighting>(m_lighting).key);
    log::expect(environment);
    return (*environment)->irradiance;
}

Result<void> Scene::setSpecularEnvironment(
    const TextureRef& texture, const SamplerRef& sampler
) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    SpecularEnvironmentAssets environment{
        .texture = texture, .sampler = sampler
    };
    if (const auto ready = environment.snapshot(); not ready) {
        return Error::unexpected(ready.error());
    }
    m_specularEnvironment = std::move(environment);
    return {};
}

Result<void> Scene::clearSpecularEnvironment() {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    m_specularEnvironment.reset();
    return {};
}

Opt<SpecularEnvironmentAssets> Scene::specularEnvironment() const {
    m_registry->expectEngineThread();
    return m_specularEnvironment;
}

bool Scene::usesPanoramaLighting() const {
    m_registry->expectEngineThread();
    return std::holds_alternative<PanoramaLighting>(m_lighting);
}

}  // namespace sl
