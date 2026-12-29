#pragma once

#include <kcore/Concepts.hh>
#include <unordered_map>
#include <variant>

#include "AssetGuid.hh"
#include "AssetStore.hh"
#include "EnvironmentMap.hh"
#include "Geometry.hh"
#include "Model.hh"
#include "Sampler.hh"
#include "Shader.hh"
#include "Texture.hh"
#include "loaders/EnvironmentFilter.hh"
#include "starlight/core/Config.hh"

namespace sl {

class AssetSystem : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit AssetSystem(const Config& cfg, RendererProxy proxy);
    ~AssetSystem();

    Result<ShaderRef> loadShader(const kc::Path& path);
    Result<TextureRef> createTexture(const TextureUploadData& data);
    Result<TextureRef> loadTexture(const kc::Path& path);
    Result<EnvironmentMap> loadEnvironmentMap(
        const kc::Path& path, EnvironmentFilter filter = EnvironmentFilter::none
    );
    Result<EnvironmentMap> loadEnvironmentMap(
        const AssetLookup& lookup, const AssetGuid& guid
    );
    Result<SamplerRef> createSampler(const SamplerDescription& description);
    // Bounds validation completes before submitting the geometry upload.
    // Renderer failures are reported through the returned reference.
    Result<GeometryRef> createGeometry(const GeometryData& data);

    Result<ModelRef> loadModel(
        const kc::Path& path, const MaterialRef& material
    );
    Result<ModelRef> loadModel(
        const kc::Path& path, const ShaderRef& metallicRoughnessShader
    );

    Result<ModelRef> loadModel(
        const AssetLookup& lookup, const AssetGuid& guid,
        const ShaderRef& shader
    );

    bool isOnEngineThread() const;
    Result<void> update();

    // Publishes queued creations/replacements and waits for requested releases.
    // Creation errors remain available through each asset reference.
    Result<void> waitForPending();

    // Release all references first. Waits for queued creation and destruction;
    // the renderer must remain running until this completes.
    Result<void> shutdown();

   private:
    void checkThread() const;
    bool hasReferences() const;

    using ShaderStore = AssetStore<ShaderAsset, ShaderRef>;
    using TextureStore = AssetStore<TextureAsset, TextureRef>;
    using SamplerStore = AssetStore<SamplerAsset, SamplerRef>;
    using GeometryStore = AssetStore<GeometryAsset, GeometryRef>;
    using ShaderPaths = std::unordered_map<Str, std::weak_ptr<ShaderAsset>>;
    using ModelMaterialSource = std::variant<MaterialRef, ShaderRef>;

    Result<EnvironmentMap> loadEnvironmentFile(
        const kc::Path& fullPath, EnvironmentFilter filter
    );

    Result<ModelRef> loadGltfModel(
        const kc::Path& path, const ModelMaterialSource& material
    );

    kc::Path m_assetPath;
    RendererProxy m_proxy;
    ShaderStore m_shaders;
    TextureStore m_textures;
    SamplerStore m_samplers;
    GeometryStore m_geometry;
    ShaderPaths m_shaderPaths;
    const std::thread::id m_thread{std::this_thread::get_id()};
    bool m_closed{false};
};

}  // namespace sl
