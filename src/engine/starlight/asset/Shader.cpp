#include "Shader.hh"

#include "loaders/ShaderLoader.hh"

namespace sl {

ShaderAsset::ShaderAsset(RendererProxy proxy) : m_proxy(std::move(proxy)) {}

Result<void> ShaderAsset::initialize(const kc::Path& path) {
    m_path = path;
    return reload();
}

Result<void> ShaderAsset::reload() {
    checkThread();
    if (pending()) {
        return Error::unexpected(
            ErrorCode::assetBusy, "Shader creation or replacement is pending"
        );
    }
    auto description = ShaderLoader::loadShaderDescription(m_path);
    if (not description) {
        return fail(description.error());
    }
    Reflection reflection{
        description->entryPoints, description->vertexInputs,
        description->uniforms, description->resourceTables
    };
    auto future = m_proxy.createShaderAsync(*description);
    if (not future) {
        return fail(future.error());
    }
    m_pendingReflection = std::move(reflection);
    adoptCreationFuture(std::move(*future));
    return {};
}

void ShaderAsset::poll() {
    const auto previous = version();
    AssetRecord::poll();
    if (not pending()) {
        if (version() != previous) {
            m_currentReflection = std::move(m_pendingReflection);
        }
        m_pendingReflection.reset();
    }
}

Result<ShaderInterfaceView> ShaderAsset::interface() const {
    const auto current = handle();
    if (not current) {
        return Error::unexpected(current.error());
    }
    log::expect(
        m_currentReflection.has_value(), "Published shader has no reflection"
    );
    const auto& reflection = *m_currentReflection;
    return ShaderInterfaceView{
        reflection.entryPoints, reflection.vertexInputs, reflection.uniforms,
        reflection.resourceTables
    };
}

Result<void> ShaderRef::reload() {
    if (not m_record) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Empty shader reference"
        );
    }
    return m_record->reload();
}

Result<ShaderInterfaceView> ShaderRef::interface() const {
    if (not m_record) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Empty shader reference"
        );
    }
    return m_record->interface();
}

}  // namespace sl
