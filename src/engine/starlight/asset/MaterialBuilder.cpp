#include "MaterialBuilder.hh"

#include <algorithm>

namespace sl {

MaterialBuilder& MaterialBuilder::withShader(ShaderRef shader) {
    m_description.shader = std::move(shader);
    return *this;
}

MaterialBuilder& MaterialBuilder::withBaseColorTexture(
    TextureRef texture, SamplerRef sampler
) {
    m_description.textureBindings = {{
        .name = "draw",
        .texture = std::move(texture),
        .sampler = std::move(sampler),
    }};
    return *this;
}

MaterialBuilder& MaterialBuilder::withBaseColor(Vec4f color) {
    auto block = ShaderParameterBlock::fromValue("baseColor", color);
    auto& parameters = m_description.parameters;
    const auto existing =
        std::ranges::find(parameters, block.name, &ShaderParameterBlock::name);
    if (existing == parameters.end()) {
        parameters.push_back(std::move(block));
    } else {
        *existing = std::move(block);
    }
    return *this;
}

MaterialBuilder& MaterialBuilder::withShadowCasting(bool enabled) {
    m_description.castsShadows = enabled;
    return *this;
}

Result<MaterialRef> MaterialBuilder::build() const {
    const auto& bindings = m_description.textureBindings;
    if (not bindings.empty() && bindings.front().texture.isCube()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Base color requires a 2D texture"
        );
    }
    return Material::create(m_description);
}

}  // namespace sl
