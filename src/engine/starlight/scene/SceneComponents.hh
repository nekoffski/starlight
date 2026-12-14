#pragma once

#include "ecs/Registry.hh"
#include "starlight/asset/Model.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"

namespace sl {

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

}  // namespace sl
