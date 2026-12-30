#include "AssetSystem.hh"

#include <array>
#include <kcore/String.hh>

#include "MaterialBuilder.hh"
#include "loaders/GltfLoader.hh"
#include "loaders/HdrPanoramaLoader.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace sl {
namespace {

constexpr u32 panoramaCubeFaceSize = 256;

Str shaderCacheKey(const kc::Path& path) {
    kc::Path key{path.isAbsolute() ? "/" : ""};
    for (const auto& component : kc::split(path.str(), "/")) {
        if (not component.empty() && component != ".") {
            key = kc::Path::join(key, component);
        }
    }
    return key.str();
}

Result<std::vector<MaterialRef>> publishModelMaterials(
    AssetSystem& assets, const MaterialRef& material
) {
    if (const auto r = assets.waitForPending(); not r) {
        return Error::unexpected(r.error());
    }
    if (const auto r = material->validateResources(); not r) {
        return Error::unexpected(r.error());
    }
    return std::vector<MaterialRef>{material};
}

Result<std::vector<MaterialRef>> publishModelMaterials(
    AssetSystem& assets, const ShaderRef& shader,
    const GltfMaterials& descriptions
) {
    std::vector<TextureRef> textures;
    textures.reserve(descriptions.textures.size());
    for (const auto& upload : descriptions.textures) {
        auto texture = assets.createTexture(upload);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        textures.push_back(std::move(*texture));
    }

    std::vector<SamplerRef> samplers;
    samplers.reserve(descriptions.samplers.size());
    for (const auto& description : descriptions.samplers) {
        auto sampler = assets.createSampler(description);
        if (not sampler) {
            return Error::unexpected(sampler.error());
        }
        samplers.push_back(std::move(*sampler));
    }

    if (const auto r = assets.waitForPending(); not r) {
        return Error::unexpected(r.error());
    }

    std::vector<MaterialRef> materials;
    materials.reserve(descriptions.entries.size());
    for (const auto& description : descriptions.entries) {
        const MetallicRoughnessParameters surface{
            .perceptualRoughness = description.roughness,
            .metallic = description.metallic,
            .emissiveRadiance = description.emissive,
        };
        MaterialBuilder builder;
        builder.withShader(shader)
            .withBaseColorTexture(
                textures[description.baseColorMap.texture],
                samplers[description.baseColorMap.sampler]
            )
            .withBaseColor(description.baseColor)
            .addParameter(Str{MetallicRoughnessParameters::blockName}, surface)
            .withShadowCasting();
        if (const auto& map = description.normalMap) {
            builder.withNormalTexture(
                textures[map->texture], samplers[map->sampler],
                description.normalScale
            );
        }
        if (const auto& map = description.metallicRoughnessMap) {
            builder.withMetallicRoughnessTexture(
                textures[map->texture], samplers[map->sampler]
            );
        }
        if (const auto& map = description.emissiveMap) {
            builder.withEmissiveTexture(
                textures[map->texture], samplers[map->sampler]
            );
        }
        auto material = builder.build();
        if (not material) {
            return Error::unexpected(material.error());
        }
        materials.push_back(std::move(*material));
    }
    return materials;
}

}  // namespace

AssetSystem::AssetSystem(const Config& cfg, RendererProxy proxy)
    : m_assetPath(cfg.paths.assets),
      m_proxy(std::move(proxy)),
      m_shaders(m_proxy, &RendererProxy::requestShaderRelease),
      m_textures(m_proxy, &RendererProxy::requestTextureRelease),
      m_samplers(m_proxy, &RendererProxy::requestSamplerRelease),
      m_geometry(m_proxy, &RendererProxy::requestPrimitiveRelease) {}

AssetSystem::~AssetSystem() { log::expect(shutdown()); }

bool AssetSystem::isOnEngineThread() const {
    return m_thread == std::this_thread::get_id();
}

void AssetSystem::checkThread() const {
    log::expect(isOnEngineThread(), "AssetSystem requires its engine thread");
}

bool AssetSystem::hasReferences() const {
    return m_shaders.hasReferences() || m_textures.hasReferences() ||
           m_samplers.hasReferences() || m_geometry.hasReferences();
}

Result<ShaderRef> AssetSystem::loadShader(const kc::Path& path) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }
    const auto fullPath = kc::Path::join(m_assetPath, path);
    const auto key = shaderCacheKey(fullPath);
    if (const auto found = m_shaderPaths.find(key);
        found != m_shaderPaths.end()) {
        if (auto record = found->second.lock()) {
            return ShaderStore::reference(std::move(record));
        }
    }
    const auto entry = m_shaderPaths.try_emplace(key).first;
    auto shader = m_shaders.create(fullPath);
    if (not shader) {
        m_shaderPaths.erase(entry);
        return Error::unexpected(shader.error());
    }
    entry->second = ShaderStore::weakReference(*shader);
    return shader;
}

Result<TextureRef> AssetSystem::createTexture(const TextureUploadData& data) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }
    return m_textures.create(data);
}

Result<TextureRef> AssetSystem::loadTexture(const kc::Path& path) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }
    const auto fullPath = kc::Path::join(m_assetPath, path);
    if (not fullPath.endsWith(".hdr")) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unsupported texture format: {}",
            fullPath.str()
        );
    }

    const auto cube = HdrPanoramaLoader::load(fullPath, panoramaCubeFaceSize);
    if (not cube) {
        return Error::unexpected(
            cube.error().code(), "Could not load HDR panorama '{}': {}",
            fullPath.str(), cube.error().message()
        );
    }
    return createTexture(*cube);
}

Result<EnvironmentMap> AssetSystem::loadEnvironmentMap(
    const kc::Path& path, EnvironmentFilter filter
) {
    return loadEnvironmentFile(kc::Path::join(m_assetPath, path), filter);
}

Result<EnvironmentMap> AssetSystem::loadEnvironmentMap(
    const AssetLookup& lookup, const AssetGuid& guid
) {
    checkThread();
    if (not lookup) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing asset lookup for {}",
            guid.text()
        );
    }
    const auto file = lookup(guid, AssetKind::panorama);
    if (not file) {
        return Error::unexpected(
            file.error().code(), "Cannot resolve panorama '{}': {}",
            guid.text(), file.error().message()
        );
    }
    auto result = loadEnvironmentFile(*file, EnvironmentFilter::none);
    if (not result) {
        return Error::unexpected(
            result.error().code(), "Panorama '{}' at '{}': {}", guid.text(),
            file->str(), result.error().message()
        );
    }
    return result;
}

Result<EnvironmentMap> AssetSystem::loadEnvironmentFile(
    const kc::Path& fullPath, EnvironmentFilter filter
) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }
    if (not fullPath.endsWith(".hdr")) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Unsupported environment map format: {}", fullPath.str()
        );
    }

    const auto map = HdrPanoramaLoader::loadEnvironmentMap(
        fullPath, panoramaCubeFaceSize, filter
    );
    if (not map) {
        return Error::unexpected(
            map.error().code(), "Could not load environment map '{}': {}",
            fullPath.str(), map.error().message()
        );
    }
    auto radiance = createTexture(map->radiance);
    if (not radiance) {
        return Error::unexpected(radiance.error());
    }
    return EnvironmentMap{std::move(*radiance), map->diffuseIrradiance};
}

Result<SamplerRef> AssetSystem::createSampler(
    const SamplerDescription& description
) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }
    return m_samplers.create(description);
}

Result<GeometryRef> AssetSystem::createGeometry(const GeometryData& data) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }
    return m_geometry.create(data);
}

Result<ModelRef> AssetSystem::loadModel(
    const kc::Path& path, const MaterialRef& material
) {
    return loadGltfModel(kc::Path::join(m_assetPath, path), material);
}

Result<ModelRef> AssetSystem::loadModel(
    const kc::Path& path, const ShaderRef& metallicRoughnessShader
) {
    return loadGltfModel(
        kc::Path::join(m_assetPath, path), metallicRoughnessShader
    );
}

Result<ModelRef> AssetSystem::loadModel(
    const AssetLookup& lookup, const AssetGuid& guid, const ShaderRef& shader
) {
    checkThread();
    if (not lookup) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing asset lookup for {}",
            guid.text()
        );
    }
    const auto file = lookup(guid, AssetKind::model);
    if (not file) {
        return Error::unexpected(
            file.error().code(), "Cannot resolve model '{}': {}", guid.text(),
            file.error().message()
        );
    }
    auto result = loadGltfModel(*file, shader);
    if (not result) {
        return Error::unexpected(
            result.error().code(), "Model '{}' at '{}': {}", guid.text(),
            file->str(), result.error().message()
        );
    }
    return result;
}

Result<ModelRef> AssetSystem::loadGltfModel(
    const kc::Path& fullPath, const ModelMaterialSource& material
) {
    checkThread();
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Asset system is closed"
        );
    }

    const auto* materialOverride = std::get_if<MaterialRef>(&material);
    if (materialOverride) {
        if (not *materialOverride) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Model requires a material"
            );
        }
        if (const auto r = (*materialOverride)->validateResources(); not r) {
            return Error::unexpected(r.error());
        }
    } else {
        const auto shader = std::get<ShaderRef>(material).handle();
        if (not shader) {
            return Error::unexpected(shader.error());
        }
    }

    const auto materialMode = materialOverride ? GltfMaterialMode::override
                                               : GltfMaterialMode::authored;
    auto model = GltfLoader::load(fullPath, materialMode);
    if (not model) {
        return Error::unexpected(
            model.error().code(), "Could not load model '{}': {}",
            fullPath.str(), model.error().message()
        );
    }

    using MeshParts = std::vector<MeshPart>;
    std::vector<MeshParts> parts;
    parts.reserve(model->meshes.size());
    for (const auto& mesh : model->meshes) {
        auto& meshParts = parts.emplace_back();
        meshParts.reserve(mesh.primitives.size());
        for (const auto& primitive : mesh.primitives) {
            auto geometry = createGeometry(primitive.geometry);
            if (not geometry) {
                return Error::unexpected(geometry.error());
            }
            meshParts.push_back({.geometry = std::move(*geometry)});
        }
    }
    const auto materials =
        materialOverride
            ? publishModelMaterials(*this, *materialOverride)
            : publishModelMaterials(
                  *this, std::get<ShaderRef>(material), model->materials
              );
    if (not materials) {
        return Error::unexpected(materials.error());
    }

    std::vector<MeshRef> meshes;
    meshes.reserve(parts.size());
    for (u64 i = 0; i < parts.size(); ++i) {
        auto& meshParts = parts[i];
        if (meshParts.empty()) {
            meshes.emplace_back();
            continue;
        }
        const auto& primitives = model->meshes[i].primitives;
        for (u64 part = 0; part < meshParts.size(); ++part) {
            meshParts[part].material =
                (*materials)[primitives[part].materialSlot];
        }
        auto mesh = Mesh::create(std::move(meshParts));
        if (not mesh) {
            return Error::unexpected(mesh.error());
        }
        meshes.push_back(std::move(*mesh));
    }

    std::vector<ModelNode> nodes;
    nodes.reserve(model->nodes.size());
    for (auto& entry : model->nodes) {
        if (entry.meshIndex) {
            entry.node.mesh = meshes[*entry.meshIndex];
        }
        nodes.push_back(std::move(entry.node));
    }
    return Model::create(std::move(nodes));
}

Result<void> AssetSystem::update() {
    checkThread();
    if (m_closed) {
        return {};
    }
    const std::array results{
        m_shaders.update(), m_textures.update(), m_samplers.update(),
        m_geometry.update()
    };
    std::erase_if(m_shaderPaths, [](const auto& entry) {
        return entry.second.expired();
    });
    for (const auto& r : results) {
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> AssetSystem::waitForPending() {
    checkThread();
    if (m_closed) {
        return {};
    }
    // The first barrier completes creation; the second completes cleanup.
    auto r = m_proxy.flushPendingFrames();
    if (not r) {
        return r;
    }
    r = update();
    if (not r) {
        return r;
    }
    return m_proxy.flushPendingFrames();
}

Result<void> AssetSystem::shutdown() {
    checkThread();
    if (m_closed) {
        return {};
    }
    if (hasReferences()) {
        return Error::unexpected(
            ErrorCode::assetInUse,
            "Release all asset references before shutting down AssetSystem"
        );
    }
    const auto r = waitForPending();
    if (not r) {
        return r;
    }
    m_closed = true;
    return {};
}

}  // namespace sl
