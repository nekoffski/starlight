#include "Material.hh"

namespace sl {

Material::Material(ShaderHandle shader, ShaderParameters parameters)
    : m_shader(shader), m_parameters(std::move(parameters)) {}

Result<Material> Material::create(
    ShaderHandle shader, ShaderParameters parameters
) {
    if (not shader.valid()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid material shader handle"
        );
    }
    return Material{shader, std::move(parameters)};
}

}  // namespace sl
