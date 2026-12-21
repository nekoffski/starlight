#include "SceneResourceLoader.hh"

#include <algorithm>
#include <concepts>
#include <kcore/io/FileSystem.hh>
#include <limits>
#include <map>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "starlight/asset/AssetSystem.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace sl {
namespace {

bool validPath(const Str& value) {
    if (value.empty() || value.contains('\0') || kc::Path{value}.isAbsolute()) {
        return false;
    }
    return std::ranges::none_of(value | std::views::split('/'), [](auto part) {
        return std::ranges::equal(part, std::string_view{".."});
    });
}

}  // namespace

bool SceneResourceLoader::hasValidInputs(const SceneResource& resource) {
    return std::visit(
        [](const auto& item) {
            using T = std::remove_cvref_t<decltype(item)>;
            if constexpr (std::same_as<T, AttachmentResource>) {
                return not item.parent.empty() && isFinite(item.localToParent);
            } else if constexpr (std::same_as<T, PrimitiveResource>) {
                const bool supportedShape =
                    ProceduralGeometry::supportsPrimitive(item.shape);
                return supportedShape && validPath(item.shader) &&
                       isFinite(item.baseColor) &&
                       isFinite(item.emissiveRadiance) && item.metallic >= 0 &&
                       item.metallic <= 1 && item.perceptualRoughness >= 0 &&
                       item.perceptualRoughness <= 1;
            } else if constexpr (
                std::same_as<T, ModelAssetResource> ||
                std::same_as<T, PanoramaAssetResource>
            ) {
                return validPath(item.shader);
            } else {
                return validPath(item.path) && validPath(item.shader);
            }
        },
        resource
    );
}

// Only attachments depend on other entries. Their mesh must be a cube,
// leaving a single base chain to order and check for cycles.
Result<std::vector<Str>> SceneResourceLoader::buildOrder(
    const SceneResourceDescriptions& batch,
    const SceneResourceDescriptions& existing
) {
    std::vector<Str> order;
    std::map<Str, std::vector<Str>> children;
    const auto find = [&](const Str& name) -> const SceneResource* {
        if (auto it = batch.find(name); it != batch.end()) {
            return &it->second;
        }
        if (auto it = existing.find(name); it != existing.end()) {
            return &it->second;
        }
        return nullptr;
    };

    for (const auto& [key, resource] : batch) {
        if (not SceneResourceLoader::hasValidInputs(resource)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid resource '{}'", key
            );
        }
        if (const auto* attachment =
                std::get_if<AttachmentResource>(&resource)) {
            const auto* mesh = find(attachment->mesh);
            const auto* base = find(attachment->base);
            const auto* primitive =
                mesh ? std::get_if<PrimitiveResource>(mesh) : nullptr;
            const bool validMesh =
                primitive && primitive->shape == PrimitiveShape::cube;
            const bool validBase = base && not SceneResources::isSkybox(*base);
            if (not validMesh || not validBase) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Invalid dependencies of '{}': base '{}', mesh '{}'", key,
                    attachment->base, attachment->mesh
                );
            }
            children[attachment->base].push_back(key);
        } else {
            order.push_back(key);
        }
    }

    const auto appendChildren = [&](const Str& key) {
        auto it = children.find(key);
        if (it != children.end()) {
            order.insert(order.end(), it->second.begin(), it->second.end());
            children.erase(it);
        }
    };
    for (const auto& [key, resource] : existing) {
        appendChildren(key);
    }
    for (size_t i = 0; i < order.size(); ++i) {
        appendChildren(order[i]);
    }
    if (not children.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Cyclic resource dependency at '{}'", children.begin()->first
        );
    }
    return order;
}

struct SceneResourceLoader::PrimitiveAssets {
    std::map<PrimitiveShape, GeometryRef> geometry;
    TextureRef white;
    SamplerRef sampler;
};

Result<SceneResourceLoader::PrimitiveAssets>
SceneResourceLoader::makePrimitiveAssets() const {
    auto white = m_assets.createTexture(
        {.width = 1,
         .height = 1,
         .format = TextureFormat::rgba8unormSrgb,
         .pixels = {255, 255, 255, 255}}
    );
    if (not white) {
        return Error::unexpected(white.error());
    }
    auto sampler = m_assets.createSampler({});
    if (not sampler) {
        return Error::unexpected(sampler.error());
    }
    return PrimitiveAssets{.white = *white, .sampler = *sampler};
}

Result<GeometryRef> SceneResourceLoader::getOrCreatePrimitiveGeometry(
    PrimitiveAssets& assets, PrimitiveShape shape
) const {
    if (const auto existing = assets.geometry.find(shape);
        existing != assets.geometry.end()) {
        return existing->second;
    }

    const auto geometry = ProceduralGeometry::primitive(shape);
    if (not geometry) {
        return Error::unexpected(geometry.error());
    }
    auto uploaded = m_assets.createGeometry(*geometry);
    if (not uploaded) {
        return Error::unexpected(uploaded.error());
    }
    assets.geometry.emplace(shape, *uploaded);
    return *uploaded;
}

Result<ModelRef> SceneResourceLoader::makeModel(
    const SceneResource& resource, Opt<PrimitiveAssets>& primitives,
    SceneResourceBatch& batch, const SceneResources& existing
) const {
    if (const auto* attachment = std::get_if<AttachmentResource>(&resource)) {
        const auto base = resolveDependency(attachment->base, batch, existing);
        if (not base) {
            return Error::unexpected(base.error());
        }
        const auto mesh = resolveDependency(attachment->mesh, batch, existing);
        if (not mesh) {
            return Error::unexpected(mesh.error());
        }

        auto nodes = (*base)->nodes();
        const auto parent =
            std::ranges::find(nodes, attachment->parent, &ModelNode::name);
        const bool uniqueParent =
            parent != nodes.end() &&
            std::ranges::count(nodes, attachment->parent, &ModelNode::name) ==
                1;
        if (not uniqueParent ||
            nodes.size() > std::numeric_limits<u32>::max()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Expected one parent node '{}'",
                attachment->parent
            );
        }

        nodes.push_back(
            {.name = attachment->name,
             .parent = static_cast<u32>(parent - nodes.begin()),
             .localToParent = attachment->localToParent,
             .mesh = (*mesh)->nodes().front().mesh}
        );
        return Model::create(std::move(nodes));
    }

    const auto* gltf = std::get_if<GltfResource>(&resource);
    const auto* description = std::get_if<PrimitiveResource>(&resource);
    const auto* model = std::get_if<ModelAssetResource>(&resource);
    if (model && not m_lookup) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing asset lookup for {}",
            model->guid.text()
        );
    }
    if (not gltf && not description && not model) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Expected a model resource"
        );
    }

    const auto& shaderPath =
        model ? model->shader : (gltf ? gltf->shader : description->shader);
    auto shader = m_assets.loadShader(shaderPath);
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    Opt<GeometryRef> geometry;
    if (description) {
        if (not primitives) {
            auto shared = makePrimitiveAssets();
            if (not shared) {
                return Error::unexpected(shared.error());
            }
            primitives = std::move(*shared);
        }
        auto uploaded =
            getOrCreatePrimitiveGeometry(*primitives, description->shape);
        if (not uploaded) {
            return Error::unexpected(uploaded.error());
        }
        geometry = std::move(*uploaded);
    }
    if (auto r = m_assets.waitForPending(); not r) {
        return Error::unexpected(r.error());
    }
    if (model) {
        return m_assets.loadModel(m_lookup, model->guid, *shader);
    }
    if (gltf) {
        return m_assets.loadModel(gltf->path, *shader);
    }

    const MetallicRoughnessParameters surface{
        .perceptualRoughness = description->perceptualRoughness,
        .metallic = description->metallic,
        .emissiveRadiance = description->emissiveRadiance
    };
    auto material =
        MaterialBuilder{}
            .withShader(*shader)
            .withBaseColorTexture(primitives->white, primitives->sampler)
            .withBaseColor(description->baseColor)
            .addParameter(Str{MetallicRoughnessParameters::blockName}, surface)
            .withShadowCasting()
            .build();
    if (not material) {
        return Error::unexpected(material.error());
    }
    return Model::fromGeometry(*geometry, *material, description->name);
}

Result<SceneResources::LoadedSkybox> SceneResourceLoader::makeSkybox(
    const SceneResource& source
) const {
    Opt<DiffuseIrradiance> irradiance;
    TextureRef texture;
    Str shaderPath;
    if (const auto* project = std::get_if<PanoramaAssetResource>(&source)) {
        auto environment = m_assets.loadEnvironmentMap(m_lookup, project->guid);
        if (not environment) {
            return Error::unexpected(environment.error());
        }
        texture = std::move(environment->radiance);
        irradiance = environment->diffuseIrradiance;
        shaderPath = project->shader;
    } else {
        const auto& panorama = std::get<PanoramaResource>(source);
        auto loaded = m_assets.loadTexture(panorama.path);
        if (not loaded) {
            return Error::unexpected(loaded.error());
        }
        texture = std::move(*loaded);
        shaderPath = panorama.shader;
    }

    auto shader = m_assets.loadShader(shaderPath);
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    auto sampler = m_assets.createSampler(
        {.filter = TextureFilter::linear,
         .addressMode = TextureAddressMode::clampToEdge}
    );
    if (not sampler) {
        return Error::unexpected(sampler.error());
    }
    const auto geometry = ProceduralGeometry::fullscreenTriangle();
    auto triangle = m_assets.createGeometry(geometry);
    if (not triangle) {
        return Error::unexpected(triangle.error());
    }
    if (auto r = m_assets.waitForPending(); not r) {
        return Error::unexpected(r.error());
    }

    Skybox sky{
        .texture = std::move(texture),
        .sampler = *sampler,
        .shader = *shader,
        .fullscreenTriangle = *triangle
    };
    if (irradiance) {
        SceneResources::LoadedEnvironment environment{
            std::move(sky), *irradiance, geometry.vertexLayout
        };
        if (auto valid = environment.validate(); not valid) {
            return Error::unexpected(valid.error());
        }
        return environment;
    }
    if (auto r = sky.snapshot(); not r) {
        return Error::unexpected(r.error());
    }
    return sky;
}

Result<ModelRef> SceneResourceLoader::resolveDependency(
    const Str& key, SceneResourceBatch& batch, const SceneResources& existing
) {
    if (const auto it = batch.m_resources.m_models.find(key);
        it != batch.m_resources.m_models.end()) {
        return it->second;
    }

    const auto model = existing.model(key);
    if (model) {
        batch.m_dependencies.emplace(key, *model);
    }
    return model;
}

bool SceneResourceLoader::isOnEngineThread() const {
    return m_assets.isOnEngineThread();
}

Result<SceneResourceBatch> SceneResourceLoader::load(
    SceneResourceDescriptions descriptions, const SceneResources& existing
) const {
    if (not isOnEngineThread()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Resource loading requires the engine thread"
        );
    }
    if (auto result = existing.validateAdditions(descriptions); not result) {
        return Error::unexpected(result.error());
    }
    const auto order =
        SceneResourceLoader::buildOrder(descriptions, existing.descriptions());
    if (not order) {
        return Error::unexpected(order.error());
    }

    // Drain queued releases from previous edits before allocating new assets.
    if (auto ready = m_assets.waitForPending(); not ready) {
        return Error::unexpected(ready.error());
    }

    SceneResourceBatch batch;
    Opt<PrimitiveAssets> primitives;
    for (const auto& key : *order) {
        const auto& description = descriptions.at(key);
        const auto failure = [&](const Error& e) {
            return Error::unexpected(
                e.code(), "Resource '{}': {}", key, e.message()
            );
        };
        if (SceneResources::isSkybox(description)) {
            auto sky = makeSkybox(description);
            if (not sky) {
                return failure(sky.error());
            }
            batch.m_resources.m_skyboxes.emplace(key, std::move(*sky));
        } else {
            auto model = makeModel(description, primitives, batch, existing);
            if (not model) {
                return failure(model.error());
            }
            batch.m_resources.m_models.emplace(key, std::move(*model));
        }
    }

    batch.m_resources.m_descriptions = std::move(descriptions);
    return batch;
}

}  // namespace sl
