#pragma once

#include "starlight/app/Application.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/scene/Scene.hh"

namespace sl::sandbox {

class MaterialScene {
   public:
    explicit MaterialScene(AssetSystem& assets);

    Scene& scene() { return m_scene; }
    const Scene& scene() const { return m_scene; }
    const DrawOptions& drawOptions() const { return m_drawOptions; }

   private:
    Scene m_scene;
    // The render path keeps handles for these shader variants.
    ShaderRef m_rigidDepthShader;
    ShaderRef m_shadowedShader;
    DrawOptions m_drawOptions{.clearColor = {0.025f, 0.035f, 0.06f, 1.0f}};
};

}  // namespace sl::sandbox
