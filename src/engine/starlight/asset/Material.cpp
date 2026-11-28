#include "Material.hh"

#include <array>
#include <kcore/Pipeline.hh>

namespace sl {
namespace {

Result<ShaderParameters> resolveParameters(
    const MaterialDescription& description
) {
    ShaderParameters parameters{.blocks = description.parameters};
    for (const auto& binding : description.textureBindings) {
        const auto texture = binding.texture.handle();
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        const auto sampler = binding.sampler.handle();
        if (not sampler) {
            return Error::unexpected(sampler.error());
        }
        const std::array<u32, 4> indices{texture->id, sampler->id, 0, 0};
        parameters.blocks.push_back(
            ShaderParameterBlock::fromValue(binding.name, indices)
        );
        parameters.resources.textures.push_back(*texture);
        parameters.resources.samplers.push_back(*sampler);
    }
    return parameters;
}

template <typename Reference, typename Handle>
Result<void> validateHandle(const Reference& reference, Handle captured) {
    const auto handle = reference.handle();
    if (not handle) {
        return Error::unexpected(handle.error());
    }
    if (*handle != captured) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Rebuild material after asset replacement"
        );
    }
    return {};
}

}  // namespace

Material::Material(
    MaterialDescription description, ShaderParameters parameters, Guard
)
    : m_shader(std::move(description.shader)),
      m_textureBindings(std::move(description.textureBindings)),
      m_shaderVersion(m_shader.version()),
      m_parameters(std::move(parameters)),
      m_castsShadows(description.castsShadows) {}

Result<MaterialRef> Material::create(MaterialDescription description) {
    const auto resolve = [&](ShaderHandle) {
        return resolveParameters(description);
    };
    const auto createMaterial = [&](ShaderParameters parameters) {
        return std::make_shared<const Material>(
            std::move(description), std::move(parameters), Guard{}
        );
    };
    return kc::startPipeline([&] { return description.shader.handle(); })
        .then(resolve)
        .transform(createMaterial)
        .result();
}

Result<void> Material::validateResources() const {
    if (m_shader.version() != m_shaderVersion) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Rebuild material after asset replacement"
        );
    }
    const auto& resources = m_parameters.resources;
    for (size_t i = 0; i < m_textureBindings.size(); ++i) {
        const auto& binding = m_textureBindings[i];
        auto r = validateHandle(binding.texture, resources.textures[i]);
        if (not r) {
            return r;
        }
        r = validateHandle(binding.sampler, resources.samplers[i]);
        if (not r) {
            return r;
        }
    }
    return {};
}

}  // namespace sl
