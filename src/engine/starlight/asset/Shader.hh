#pragma once

#include <kcore/io/FileSystem.hh>
#include <vector>

#include "Asset.hh"
#include "starlight/renderer/RendererProxy.hh"
#include "starlight/renderer/core/Shader.hh"

namespace sl {

class ShaderAsset : public AssetRecord<ShaderHandle> {
   public:
    Result<void> reload();
    void poll();
    Result<ShaderInterfaceView> interface() const;

   private:
    struct Reflection {
        ShaderEntryPoints entryPoints;
        Opt<ShaderVertexInputs> vertexInputs;
        std::vector<ShaderUniform> uniforms;
        std::vector<ShaderResourceTable> resourceTables;
    };

    template <typename, typename>
    friend class AssetStore;

    explicit ShaderAsset(RendererProxy proxy);
    Result<void> initialize(const kc::Path& path);

    RendererProxy m_proxy;
    kc::Path m_path;
    Opt<Reflection> m_currentReflection;
    Opt<Reflection> m_pendingReflection;
};

class ShaderRef : public AssetRef<ShaderAsset> {
   public:
    ShaderRef() = default;

    // Reads the original shader path again, then queues a replacement.
    Result<void> reload();

    // Engine-thread borrow valid until the next successful publication.
    Result<ShaderInterfaceView> interface() const;

   private:
    template <typename, typename>
    friend class AssetStore;

    explicit ShaderRef(std::shared_ptr<ShaderAsset> record) noexcept
        : AssetRef(std::move(record)) {}
};

}  // namespace sl
