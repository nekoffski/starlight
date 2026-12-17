#include "SceneResources.hh"

#include <algorithm>
#include <filesystem>
#include <limits>
#include <set>

#include "starlight/asset/AssetSystem.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace sl {
namespace {

bool validPath(const Str& value) {
    const std::filesystem::path path{value};
    return not value.empty() && value.find('\0') == Str::npos &&
           path.is_relative() && std::ranges::find(path, "..") == path.end();
}

}  // namespace

bool SceneResources::validInputs(const SceneResource& resource) {
    return std::visit(
        [](const auto& item) {
            using T = std::remove_cvref_t<decltype(item)>;
            if constexpr (std::same_as<T, AttachmentResource>) {
                return not item.parent.empty() && isFinite(item.localToParent);
            } else if constexpr (std::same_as<T, CubeResource>) {
                return validPath(item.shader) && isFinite(item.baseColor) &&
                       isFinite(item.emissiveRadiance) && item.metallic >= 0 &&
                       item.metallic <= 1 && item.perceptualRoughness >= 0 &&
                       item.perceptualRoughness <= 1;
            } else if constexpr (std::same_as<T, ModelAssetResource>) {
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
Result<std::vector<Str>> SceneResources::buildOrder(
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
    std::set<AssetGuid> ids;
    for (const auto& [key, resource] : existing) {
        if (const auto* model = std::get_if<ModelAssetResource>(&resource)) {
            ids.insert(model->guid);
        }
    }
    for (const auto& [key, resource] : batch) {
        if (const auto* model = std::get_if<ModelAssetResource>(&resource);
            model && not ids.insert(model->guid).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate model GUID '{}' at '{}'", model->guid.text(), key
            );
        }
        if (key.empty() || existing.contains(key) ||
            not validInputs(resource)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid or duplicate resource '{}'", key
            );
        }
        if (const auto* attachment =
                std::get_if<AttachmentResource>(&resource)) {
            const auto* mesh = find(attachment->mesh);
            const auto* base = find(attachment->base);
            const bool validMesh =
                mesh && std::holds_alternative<CubeResource>(*mesh);
            const bool validBase =
                base && not std::holds_alternative<PanoramaResource>(*base);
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

struct SceneResources::CubeAssets {
    GeometryRef geometry;
    TextureRef white;
    SamplerRef sampler;
};

Result<SceneResources::CubeAssets> SceneResources::makeCubeAssets(
    AssetSystem& assets
) {
    auto geometry = assets.createGeometry(ProceduralGeometry::cube());
    if (not geometry) {
        return Error::unexpected(geometry.error());
    }
    auto white = assets.createTexture(
        {.width = 1,
         .height = 1,
         .format = TextureFormat::rgba8unormSrgb,
         .pixels = {255, 255, 255, 255}}
    );
    if (not white) {
        return Error::unexpected(white.error());
    }
    auto sampler = assets.createSampler({});
    if (not sampler) {
        return Error::unexpected(sampler.error());
    }
    return CubeAssets{*geometry, *white, *sampler};
}

Result<ModelRef> SceneResources::makeModel(
    AssetSystem& assets, const SceneResource& resource, Opt<CubeAssets>& cube,
    const AssetLookup& lookup
) const {
    if (const auto* attachment = std::get_if<AttachmentResource>(&resource)) {
        const auto base = model(attachment->base);
        const auto mesh = model(attachment->mesh);
        if (not base) {
            return Error::unexpected(base.error());
        }
        if (not mesh) {
            return Error::unexpected(mesh.error());
        }
        auto nodes = (*base)->nodes();
        auto parent =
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
    const auto* description = std::get_if<CubeResource>(&resource);
    const auto* model = std::get_if<ModelAssetResource>(&resource);
    if (model && not lookup) {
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
    auto shader = assets.loadShader(shaderPath);
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    if (description && not cube) {
        auto shared = makeCubeAssets(assets);
        if (not shared) {
            return Error::unexpected(shared.error());
        }
        cube = std::move(*shared);
    }
    if (auto r = assets.waitForPending(); not r) {
        return Error::unexpected(r.error());
    }
    if (model) {
        return assets.loadModel(lookup, model->guid, *shader);
    }
    if (gltf) {
        return assets.loadModel(gltf->path, *shader);
    }
    const MetallicRoughnessParameters surface{
        .perceptualRoughness = description->perceptualRoughness,
        .metallic = description->metallic,
        .emissiveRadiance = description->emissiveRadiance
    };
    auto material =
        MaterialBuilder{}
            .withShader(*shader)
            .withBaseColorTexture(cube->white, cube->sampler)
            .withBaseColor(description->baseColor)
            .addParameter(Str{MetallicRoughnessParameters::blockName}, surface)
            .build();
    if (not material) {
        return Error::unexpected(material.error());
    }
    return Model::fromGeometry(cube->geometry, *material, description->name);
}

Result<Skybox> SceneResources::makePanorama(
    AssetSystem& assets, const PanoramaResource& source
) {
    auto texture = assets.loadTexture(source.path);
    if (not texture) {
        return Error::unexpected(texture.error());
    }
    auto shader = assets.loadShader(source.shader);
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    auto sampler = assets.createSampler(
        {.filter = TextureFilter::linear,
         .addressMode = TextureAddressMode::clampToEdge}
    );
    if (not sampler) {
        return Error::unexpected(sampler.error());
    }
    auto triangle =
        assets.createGeometry(ProceduralGeometry::fullscreenTriangle());
    if (not triangle) {
        return Error::unexpected(triangle.error());
    }
    if (auto r = assets.waitForPending(); not r) {
        return Error::unexpected(r.error());
    }
    Skybox sky{*texture, *sampler, *shader, *triangle};
    if (auto r = sky.snapshot(); not r) {
        return Error::unexpected(r.error());
    }
    return sky;
}

Result<void> SceneResources::add(
    AssetSystem& assets, SceneResourceDescriptions descriptions,
    const AssetLookup& lookup
) {
    auto order = buildOrder(descriptions, m_descriptions);
    if (not order) {
        return Error::unexpected(order.error());
    }
    auto staged = *this;
    Opt<CubeAssets> cube;
    for (const auto& key : *order) {
        const auto& description = descriptions.at(key);
        const auto failure = [&](const Error& e) {
            return Error::unexpected(
                e.code(), "Resource '{}': {}", key, e.message()
            );
        };
        if (const auto* panorama =
                std::get_if<PanoramaResource>(&description)) {
            auto sky = makePanorama(assets, *panorama);
            if (not sky) {
                return failure(sky.error());
            }
            staged.m_skyboxes.emplace(key, std::move(*sky));
        } else {
            auto model = staged.makeModel(assets, description, cube, lookup);
            if (not model) {
                return failure(model.error());
            }
            staged.m_models.emplace(key, std::move(*model));
        }
    }
    staged.m_descriptions.merge(descriptions);
    *this = std::move(staged);
    return {};
}

Result<ModelRef> SceneResources::model(const Str& key) const {
    auto it = m_models.find(key);
    if (it == m_models.end()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown model '{}'", key
        );
    }
    return it->second;
}

Result<Skybox> SceneResources::skybox(const Str& key) const {
    auto it = m_skyboxes.find(key);
    if (it == m_skyboxes.end()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown skybox '{}'", key
        );
    }
    return it->second;
}

Result<Str> SceneResources::keyFor(const ModelRef& model) const {
    for (const auto& [key, ref] : m_models) {
        if (ref == model) {
            return key;
        }
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument,
        "Model has no scene resource description"
    );
}

Result<Str> SceneResources::keyFor(const Skybox& sky) const {
    for (const auto& [key, ref] : m_skyboxes) {
        const bool matches = ref.texture == sky.texture &&
                             ref.sampler == sky.sampler &&
                             ref.shader == sky.shader &&
                             ref.fullscreenTriangle == sky.fullscreenTriangle;
        if (matches) {
            return key;
        }
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument,
        "Skybox has no scene resource description"
    );
}

}  // namespace sl
