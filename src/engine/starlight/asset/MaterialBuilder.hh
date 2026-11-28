#pragma once

#include <type_traits>
#include <utility>

#include "Material.hh"
#include "starlight/math/Math.hh"

namespace sl {

class MaterialBuilder {
   public:
    explicit MaterialBuilder(ShaderRef shader)
        : m_description{.shader = std::move(shader)} {}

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

    MaterialBuilder& withBaseColor(Vec4f color);
    MaterialBuilder& withShadowCasting(bool enabled = true);

    Result<MaterialRef> build() const;

   private:
    MaterialDescription m_description;
};

}  // namespace sl
