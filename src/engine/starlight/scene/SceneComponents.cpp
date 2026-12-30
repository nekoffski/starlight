#include "SceneComponents.hh"

#include <memory>
#include <variant>

#include "starlight/math/BoundingBox.hh"

namespace sl {

Result<Transform> Transform::fromValues(const TransformValues& values) {
    const auto matrix = values.matrix();
    if (not matrix) {
        return Error::unexpected(matrix.error());
    }

    Transform result{*matrix};
    result.m_authoredValues = values;
    return result;
}

Result<Transform> Transform::withPosition(Vec3f position) const {
    if (not isFinite(position)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Transform position must be finite"
        );
    }
    if (m_authoredValues) {
        auto values = *m_authoredValues;
        values.position = position;
        return fromValues(values);
    }

    auto matrix = m_entityToWorld;
    matrix[3] = Vec4f{position, matrix[3].w};
    return Transform{matrix};
}

PointLight PointLightComponent::atPosition(Vec3f position) const {
    return {
        .position = position,
        .color = color,
        .intensity = intensity,
        .range = range,
        .castsShadows = castsShadows,
        .cone = cone,
    };
}

RectLight RectLightComponent::atPosition(Vec3f center) const {
    return {
        .center = center,
        .halfWidth = halfWidth,
        .halfHeight = halfHeight,
        .radiance = radiance,
        .range = range
    };
}

DirectionalLightComponent::DirectionalLightComponent(
    const DirectionalLight& light
)
    : DirectionalLightComponent(DirectionalLightValues::fromLight(light)) {}

DirectionalLightComponent::DirectionalLightComponent(
    const DirectionalLightValues& values
)
    : m_values(values),
      m_light(
          std::make_shared<const DirectionalLight>(
              values.directionTo(), values.intensity, values.color
          )
      ) {}

namespace details {

template <>
Result<void> validateComponent(const Transform& component) {
    if (not isFinite(component.entityToWorld())) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene transform must be finite"
        );
    }
    return {};
}

template <>
Result<void> validateComponent(const ModelComponent& component) {
    if (not component.model) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene model requires a model"
        );
    }
    return {};
}

template <>
Result<void> validateComponent(const BoundingBoxComponent& component) {
    if (const auto* box = std::get_if<CustomBounds>(&component.source);
        box && not BoundingBox::fromCenter(box->center, box->halfExtents)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid custom bounding box"
        );
    }
    return {};
}

template <>
void completeComponentAddition<ModelComponent>(EntityWriter& writer) {
    if (not writer.contains<BoundingBoxComponent>()) {
        writer.add<BoundingBoxComponent>();
    }
}

template <>
Result<void> validateComponent(const PointLightComponent& component) {
    return component.atPosition(Vec3f{0.0f}).validate();
}

template <>
Result<void> validateComponent(const RectLightComponent& component) {
    return component.atPosition(Vec3f{0.0f}).validate();
}

template <>
Result<void> validateComponent(const DirectionalLightComponent& component) {
    const auto light = component.light();
    if (not light) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Missing directional light reference"
        );
    }
    return light->validate();
}

}  // namespace details

}  // namespace sl
