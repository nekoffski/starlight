#pragma once

#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct ShaderParameters {
    std::vector<ShaderParameterBlock> blocks;
    ShaderResourceDependencies resources;
};

class Material {
   public:
    static Result<Material> create(
        ShaderHandle shader, ShaderParameters parameters
    );

    ShaderHandle shader() const { return m_shader; }
    const ShaderParameters& parameters() const { return m_parameters; }

   private:
    explicit Material(ShaderHandle shader, ShaderParameters parameters);

    ShaderHandle m_shader;
    ShaderParameters m_parameters;
};

}  // namespace sl
