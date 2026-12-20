#include "Scene.hh"

namespace sl {

Result<SkyboxBackground> Skybox::snapshot() const {
    const auto cube = texture.handle();
    if (not cube) {
        return Error::unexpected(cube.error());
    }
    if (not texture.isCube()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Skybox requires a color cubemap"
        );
    }
    const auto sampling = sampler.handle();
    if (not sampling) {
        return Error::unexpected(sampling.error());
    }
    const auto program = shader.handle();
    if (not program) {
        return Error::unexpected(program.error());
    }
    const auto triangle = fullscreenTriangle.handle();
    if (not triangle) {
        return Error::unexpected(triangle.error());
    }
    return SkyboxBackground{
        .texture = *cube,
        .sampler = *sampling,
        .shader = *program,
        .fullscreenTriangle = *triangle,
    };
}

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

Result<void> Scene::setSkybox(const Skybox& skybox) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    const auto background = skybox.snapshot();
    if (not background) {
        return Error::unexpected(background.error());
    }
    m_background = skybox;
    return {};
}

Result<void> Scene::clearSkybox() {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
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
    m_diffuseIrradiance = irradiance;
    return {};
}

Result<void> Scene::clearDiffuseIrradiance() {
    return setDiffuseIrradiance({});
}

const DiffuseIrradiance& Scene::diffuseIrradiance() const {
    m_registry->expectEngineThread();
    return m_diffuseIrradiance;
}

Result<Entity> Scene::addModel(ModelRef model, Mat4f modelToWorld) {
    return m_registry->createEntity(
        ModelComponent{std::move(model)}, Transform{modelToWorld}
    );
}

Result<void> Scene::setTransform(Entity entity, Mat4f modelToWorld) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    if (not m_registry->hasComponent<ModelComponent>(entity)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown scene model entity"
        );
    }
    return entity.set(Transform{modelToWorld});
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
                           }
    );
}

Result<void> Scene::setPointLightPosition(Entity entity, Vec3f position) {
    if (const auto r = m_registry->checkWrite(); not r) {
        return r;
    }
    if (not m_registry->hasComponent<PointLightComponent>(entity)) {
        return details::invalidEntityOperation("Unknown point light entity");
    }
    auto transform = entity.read<Transform>();
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    const auto moved = transform->withPosition(position);
    if (not moved) {
        return Error::unexpected(moved.error());
    }
    return entity.set(*moved);
}

}  // namespace sl
