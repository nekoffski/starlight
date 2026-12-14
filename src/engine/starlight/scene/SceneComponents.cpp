#include "SceneComponents.hh"

namespace sl {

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

}  // namespace sl
