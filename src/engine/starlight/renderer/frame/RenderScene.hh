#pragma once

#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/core/Primitive.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"
#include "starlight/renderer/lighting/RectLight.hh"
#include "starlight/renderer/sky/Background.hh"

namespace sl {

struct SampledTextureRequirement {
    TextureHandle texture;
    ShaderResourceKind kind;
};

// Draws primitives with the same shader, parameters, and sampled resources.
struct DrawGroup {
    std::vector<PrimitiveDraw> primitives;
    ShaderHandle shader;
    std::vector<ShaderParameterBlock> parameters;
    ShaderResourceDependencies sampledResources;
    bool castsShadows{false};
    // Type requirements for declared draw dependencies.
    std::vector<SampledTextureRequirement> textureRequirements;
};

struct SpecularEnvironment {
    TextureHandle texture;
    SamplerHandle sampler;

    ShaderResourceDependencies resources() const {
        return {.textures = {texture}, .samplers = {sampler}};
    }
};

struct RenderScene {
    std::vector<DrawGroup> drawGroups;
    std::vector<DirectionalLightRef> directionalLights;
    std::vector<PointLight> pointLights;
    RenderBackground background;
    DiffuseIrradiance diffuseIrradiance;
    Opt<SpecularEnvironment> specularEnvironment;
    std::vector<RectLight> rectLights;
};

}  // namespace sl
