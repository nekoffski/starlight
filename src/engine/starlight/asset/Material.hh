#pragma once

#include "Sampler.hh"
#include "Shader.hh"
#include "Texture.hh"
#include "starlight/core/Core.hh"

namespace sl {

struct ShaderParameters {
    std::vector<ShaderParameterBlock> blocks;
    ShaderResourceDependencies resources;
};

// Generates a 16-byte block of texture/sampler indices and padding.
struct MaterialTextureBinding {
    Str name;
    TextureRef texture;
    SamplerRef sampler;
};

struct MaterialDescription {
    ShaderRef shader;
    std::vector<ShaderParameterBlock> parameters;
    std::vector<MaterialTextureBinding> textureBindings;
    bool castsShadows{false};
};

class Material;
using MaterialRef = std::shared_ptr<const Material>;

class Material {
    using Guard = FactoryGuard<Material>;

   public:
    static Result<MaterialRef> create(MaterialDescription description);

    explicit Material(
        MaterialDescription description, ShaderParameters parameters, Guard
    );

    const ShaderRef& shader() const { return m_shader; }
    const ShaderParameters& parameters() const { return m_parameters; }
    bool castsShadows() const { return m_castsShadows; }

    // Published replacements invalidate captured handles and packed indices.
    Result<void> validateResources() const;

   private:
    ShaderRef m_shader;
    std::vector<MaterialTextureBinding> m_textureBindings;
    u64 m_shaderVersion;
    ShaderParameters m_parameters;
    bool m_castsShadows;
};

}  // namespace sl
