#pragma once

#include "DirectionalLightValues.hh"
#include "TransformValues.hh"
#include "ecs/Registry.hh"
#include "starlight/asset/Model.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"

namespace sl {

class Transform {
   public:
    explicit Transform(Mat4f entityToWorld = Mat4f{1.0f})
        : m_entityToWorld(entityToWorld) {}
    static Result<Transform> fromValues(const TransformValues& values);

    const Mat4f& entityToWorld() const { return m_entityToWorld; }
    const Opt<TransformValues>& authoredValues() const {
        return m_authoredValues;
    }

    Result<Transform> withPosition(Vec3f position) const;
    bool operator==(const Transform&) const = default;

   private:
    Mat4f m_entityToWorld;
    Opt<TransformValues> m_authoredValues;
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
    bool operator==(const PointLightComponent&) const = default;
};

class DirectionalLightComponent {
   public:
    explicit DirectionalLightComponent(const DirectionalLight& light);
    explicit DirectionalLightComponent(const DirectionalLightValues& values);

    const DirectionalLightValues& values() const { return m_values; }
    DirectionalLightRef light() const { return m_light; }

   private:
    DirectionalLightValues m_values;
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

}  // namespace sl
