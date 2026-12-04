#pragma once

#include "starlight/app/Application.hh"
#include "starlight/asset/Sampler.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/scene/Scene.hh"

namespace sl::sandbox {

class MaterialScene {
   public:
    enum class PointShadows { disabled, enabled };

    explicit MaterialScene(AssetSystem& assets, PointShadows pointShadows);

    Scene& scene() { return m_scene; }
    const Scene& scene() const { return m_scene; }
    const DrawOptions& drawOptions() const { return m_drawOptions; }
    const ForwardShadowSettings& shadowSettings() const { return m_shadows; }

   private:
    Scene m_scene;
    // The render path keeps handles for these resources.
    ShaderRef m_rigidDepthShader;
    ShaderRef m_shadowedShader;
    SamplerRef m_pointShadowSampler;
    ForwardShadowSettings m_shadows;
    DrawOptions m_drawOptions{.clearColor = {0.025f, 0.035f, 0.06f, 1.0f}};
};

}  // namespace sl::sandbox
