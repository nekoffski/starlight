#pragma once

#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/core/Primitive.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"
#include "starlight/renderer/sky/Background.hh"

namespace sl {

struct SampledTextureRequirement {
    TextureHandle texture;
    ShaderResourceKind kind;
};

struct RenderItem {
    std::vector<PrimitiveDraw> primitives;
    ShaderHandle shader;
    std::vector<ShaderParameterBlock> parameters;
    ShaderResourceDependencies sampledResources;
    bool castsShadows{false};
    // Type requirements for declared draw dependencies.
    std::vector<SampledTextureRequirement> textureRequirements;
};

struct RenderScene {
    std::vector<RenderItem> items;
    std::vector<DirectionalLightRef> directionalLights;
    std::vector<PointLight> pointLights;
    RenderBackground background;
    DiffuseIrradiance diffuseIrradiance;
};

}  // namespace sl
