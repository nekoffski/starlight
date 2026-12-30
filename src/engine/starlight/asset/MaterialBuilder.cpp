#include "MaterialBuilder.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace sl {

MaterialBuilder& MaterialBuilder::withShader(ShaderRef shader) {
    m_description.shader = std::move(shader);
    return *this;
}

MaterialBuilder& MaterialBuilder::withTexture(
    Str name, TextureRef texture, SamplerRef sampler
) {
    auto& bindings = m_description.textureBindings;
    auto existing =
        std::ranges::find(bindings, name, &MaterialTextureBinding::name);
    MaterialTextureBinding binding{
        std::move(name), std::move(texture), std::move(sampler)
    };
    if (existing == bindings.end()) {
        bindings.push_back(std::move(binding));
    } else {
        *existing = std::move(binding);
    }
    return *this;
}

MaterialBuilder& MaterialBuilder::withBaseColorTexture(
    TextureRef texture, SamplerRef sampler
) {
    return withTexture("draw", std::move(texture), std::move(sampler));
}

MaterialBuilder& MaterialBuilder::withNormalTexture(
    TextureRef texture, SamplerRef sampler, f32 scale
) {
    m_normalScale = scale;
    return withTexture("normalMap", std::move(texture), std::move(sampler));
}

MaterialBuilder& MaterialBuilder::withMetallicRoughnessTexture(
    TextureRef texture, SamplerRef sampler
) {
    return withTexture(
        "metallicRoughnessMap", std::move(texture), std::move(sampler)
    );
}

MaterialBuilder& MaterialBuilder::withEmissiveTexture(
    TextureRef texture, SamplerRef sampler
) {
    return withTexture("emissiveMap", std::move(texture), std::move(sampler));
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
    auto description = m_description;
    const auto shader = description.shader.interface();
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    const auto declares = [&](std::string_view name) {
        return std::ranges::contains(
            shader->uniforms, name, &ShaderUniform::name
        );
    };
    const auto& bindings = description.textureBindings;
    for (const auto& binding : bindings) {
        if (binding.texture.isCube()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "{} requires a 2D texture",
                binding.name == "draw" ? "Base color" : binding.name
            );
        }
        if (binding.name != "draw" &&
            (not declares("surfaceMaps") || not declares(binding.name))) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Shader cannot sample {}",
                binding.name
            );
        }
    }

    if (declares("surfaceMaps")) {
        if (not std::isfinite(m_normalScale)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid normal scale"
            );
        }

        const auto bindMapOrDefault = [&](const Str& name) -> u32 {
            if (std::ranges::contains(
                    bindings, name, &MaterialTextureBinding::name
                )) {
                return 1;
            }
            if (declares(name)) {
                description.parameters.push_back(
                    ShaderParameterBlock::fromValue(name, std::array<u32, 4>{})
                );
            }
            return 0;
        };

        const auto hasNormal = bindMapOrDefault("normalMap");
        const auto hasMetallicRoughness =
            bindMapOrDefault("metallicRoughnessMap");
        const auto hasEmissive = bindMapOrDefault("emissiveMap");
        const SurfaceMapParameters maps{
            .normalScale = m_normalScale,
            .hasNormal = hasNormal,
            .hasMetallicRoughness = hasMetallicRoughness,
            .hasEmissive = hasEmissive,
        };
        description.parameters.push_back(
            ShaderParameterBlock::fromValue("surfaceMaps", maps)
        );
    }
    return Material::create(std::move(description));
}

}  // namespace sl
