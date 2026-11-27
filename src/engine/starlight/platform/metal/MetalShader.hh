#pragma once

#include <kcore/Concepts.hh>
#include <kcore/containers/FlatMap.hh>
#include <memory>

#include "Metal.hh"
#include "starlight/core/Core.hh"
#include "starlight/renderer/core/Shader.hh"

namespace sl {

class MetalShader : public kc::NonCopyable, public kc::NonMovable {
    using Guard = FactoryGuard<MetalShader>;

    using Functions = kc::FlatMap<ShaderStage, NS::SharedPtr<MTL::Function>>;

   public:
    static Result<std::unique_ptr<MetalShader>> create(
        MetalContext& ctx, const ShaderDescription& description
    );
    static Result<std::unique_ptr<MetalShader>> create(
        NS::SharedPtr<MTL::Library> library,
        const ShaderDescription& description
    );

    MTL::Function* function(ShaderStage stage);

    explicit MetalShader(
        NS::SharedPtr<MTL::Library> library, Functions&& functions,
        const ShaderDescription& description, Guard
    );

    const ShaderDescription& description() const { return m_description; }

   private:
    NS::SharedPtr<MTL::Library> m_library;
    Functions m_functions;
    ShaderDescription m_description;
};

}  // namespace sl
