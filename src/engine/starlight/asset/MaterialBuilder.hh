#pragma once

#include <type_traits>
#include <utility>

#include "Material.hh"
#include "starlight/math/Math.hh"

namespace sl {

class MaterialBuilder {
   public:
    MaterialBuilder& withShader(ShaderRef shader);

    MaterialBuilder& addParameter(ShaderParameterBlock block) {
        m_description.parameters.push_back(std::move(block));
        return *this;
    }

    template <typename T>
        requires std::is_trivially_copyable_v<T>
    MaterialBuilder& addParameter(Str name, const T& value) {
        return addParameter(
            ShaderParameterBlock::fromValue(std::move(name), value)
        );
    }

    // Uses the engine's base-color texture block; resolved during build().
    MaterialBuilder& withBaseColorTexture(
        TextureRef texture, SamplerRef sampler
    );

    MaterialBuilder& withNormalTexture(
        TextureRef texture, SamplerRef sampler, f32 scale = 1.0f
    );
    MaterialBuilder& withMetallicRoughnessTexture(
        TextureRef texture, SamplerRef sampler
    );
    MaterialBuilder& withEmissiveTexture(
        TextureRef texture, SamplerRef sampler
    );

    MaterialBuilder& withBaseColor(Vec4f color);
    MaterialBuilder& withShadowCasting(bool enabled = true);

    Result<MaterialRef> build() const;

   private:
    MaterialBuilder& withTexture(
        Str name, TextureRef texture, SamplerRef sampler
    );

    f32 m_normalScale{1.0f};
    MaterialDescription m_description;
};

}  // namespace sl
