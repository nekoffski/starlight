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

PointLight PointLightComponent::atPosition(Vec3f position) const {
    return {
        .position = position,
        .color = color,
        .intensity = intensity,
        .range = range,
        .castsShadows = castsShadows,
    };
}

DirectionalLightComponent::DirectionalLightComponent(
    const DirectionalLight& light
)
    : m_light(std::make_shared<const DirectionalLight>(light)) {}

namespace details {

template <>
Result<void> validateComponent(const Transform& component) {
    if (not isFinite(component.entityToWorld)) {
        return invalidEntityOperation("Scene transform must be finite");
    }
    return {};
}

template <>
Result<void> validateComponent(const ModelComponent& component) {
    if (not component.model) {
        return invalidEntityOperation("Scene model requires a model");
    }
    return {};
}

template <>
Result<void> validateComponent(const PointLightComponent& component) {
    return component.atPosition(Vec3f{0.0f}).validate();
}

template <>
Result<void> validateComponent(const DirectionalLightComponent& component) {
    const auto light = component.light();
    if (not light) {
        return invalidEntityOperation("Missing directional light reference");
    }
    return light->validate();
}

}  // namespace details

Scene::~Scene() { m_registry->close(); }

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
    Transform transform;
    transform.entityToWorld[3] = Vec4f{light.position, 1.0f};
    return m_registry->createEntity(
        transform, PointLightComponent{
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
    auto& translation = transform->entityToWorld[3];
    translation = Vec4f{position, translation.w};
    return entity.set(*transform);
}

}  // namespace sl
