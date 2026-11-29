#pragma once

#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/core/Primitive.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"

namespace sl {

struct RenderItem {
    std::vector<PrimitiveDraw> primitives;
    ShaderHandle shader;
    std::vector<ShaderParameterBlock> parameters;
    ShaderResourceDependencies sampledResources;
    bool castsShadows{false};
};

struct RenderScene {
    std::vector<RenderItem> items;
    std::vector<DirectionalLightRef> directionalLights;
    std::vector<PointLight> pointLights;
};

}  // namespace sl
