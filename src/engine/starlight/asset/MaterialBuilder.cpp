#include "MaterialBuilder.hh"

namespace sl {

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

Result<MaterialRef> MaterialBuilder::build() const {
    return Material::create(m_description);
}

}  // namespace sl
