#include "MetalShader.hh"

#include <dispatch/dispatch.h>

#include <kcore/Functional.hh>

namespace sl {

Result<std::unique_ptr<MetalShader>> MetalShader::create(
    MetalContext& ctx, const ShaderDescription& description
) {
    if (description.byteCode.empty() || description.entryPoints.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shader description"
        );
    }

    auto* pool = NS::AutoreleasePool::alloc()->init();
    KCORE_DEFER { pool->release(); };

    auto* data = dispatch_data_create(
        description.byteCode.data(), description.byteCode.size(), nullptr,
        DISPATCH_DATA_DESTRUCTOR_DEFAULT
    );

    if (not data) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create dispatch data"
        );
    }

    KCORE_NAMED_DEFER(dataReleaser) { dispatch_release(data); };

    NS::Error* nativeError = nullptr;
    auto library = NS::TransferPtr(ctx.device().newLibrary(data, &nativeError));

    if (not library) {
        return Error::unexpected(
            ErrorCode::metalError, "Could not create Metal library: {}",
            parseMetalError(nativeError)
        );
    }

    return create(std::move(library), description);
}

Result<std::unique_ptr<MetalShader>> MetalShader::create(
    NS::SharedPtr<MTL::Library> library, const ShaderDescription& description
) {
    if (not library || description.entryPoints.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid Metal shader library or entry points"
        );
    }
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    Functions functions;

    for (const auto& [stage, entryPoint] : description.entryPoints) {
        auto* name =
            NS::String::string(entryPoint.c_str(), NS::UTF8StringEncoding);

        auto function = NS::TransferPtr(library->newFunction(name));

        if (not function) {
            return Error::unexpected(
                ErrorCode::metalError, "Could not create Metal function: {}",
                entryPoint
            );
        }

        functions.emplace(stage, std::move(function));
    }

    return std::make_unique<MetalShader>(
        std::move(library), std::move(functions), description, Guard{}
    );
}

MTL::Function* MetalShader::function(ShaderStage stage) {
    const auto* result = m_functions.find(stage);
    return result ? result->get() : nullptr;
}

MetalShader::MetalShader(
    NS::SharedPtr<MTL::Library> library, Functions&& functions,
    const ShaderDescription& description, Guard
)
    : m_library(std::move(library)),
      m_functions(std::move(functions)),
      m_description(description) {}

}  // namespace sl
