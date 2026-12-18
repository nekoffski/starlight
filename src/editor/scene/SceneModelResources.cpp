#include "SceneModelResources.hh"

#include <algorithm>
#include <format>
#include <functional>
#include <utility>
#include <variant>

#include "starlight/scene/SceneResourceLoader.hh"

namespace sl::editor {

SceneModelResources::SceneModelResources(SceneModelLoading loading)
    : m_loading(std::move(loading)) {}

Result<ModelResourceCandidate> SceneModelResources::prepare(
    const ModelSource& source, const SceneResources& resources
) const {
    const auto description = describe(source);
    if (not description) {
        return Error::unexpected(description.error());
    }

    if (auto model = findModel(resources, description->resource)) {
        const auto key = resources.keyFor(*model);
        log::expect(key);
        if (const auto* guid = std::get_if<AssetGuid>(&source)) {
            if (not m_loading.lookup) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Missing project asset lookup"
                );
            }
            const auto resolved = m_loading.lookup(*guid);
            if (not resolved) {
                return Error::unexpected(resolved.error());
            }
        }
        return ModelResourceCandidate{.key = *key, .model = *model};
    }

    const auto key = newKey(resources, description->keyPrefix);
    // Both loading and reuse consult the same project lookup.
    AssetLookup lookup;
    if (m_loading.lookup) {
        lookup = std::cref(m_loading.lookup);
    }
    SceneResourceLoader loader{m_loading.assets, std::move(lookup)};
    auto batch = loader.load({{key, description->resource}}, resources);
    if (not batch) {
        return Error::unexpected(batch.error());
    }

    const auto model = batch->model(key);
    if (not model) {
        return Error::unexpected(model.error());
    }
    return ModelResourceCandidate{
        .key = key, .model = *model, .batch = std::move(*batch)
    };
}

Opt<ModelSource> SceneModelResources::sourceFor(
    const SceneResources& resources, const ModelRef& model
) {
    const auto key = resources.keyFor(model);
    if (not key) {
        return {};
    }
    const auto& description = resources.descriptions().at(*key);
    if (const auto* asset = std::get_if<ModelAssetResource>(&description)) {
        return ModelSource{asset->guid};
    }
    if (const auto* primitive = std::get_if<PrimitiveResource>(&description)) {
        return ModelSource{primitive->shape};
    }
    return {};
}

Result<SceneModelResources::Description> SceneModelResources::describe(
    const ModelSource& source
) const {
    if (const auto* shape = std::get_if<PrimitiveShape>(&source)) {
        const auto builtin =
            std::ranges::find(builtinModels, *shape, &BuiltinModel::shape);
        if (builtin == builtinModels.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unknown built-in model"
            );
        }
        return Description{
            .resource =
                PrimitiveResource{
                    .shape = *shape,
                    .name = Str{builtin->nodeName},
                    .shader = m_loading.modelShaderPath
                },
            .keyPrefix = Str{builtin->resourceKey}
        };
    }
    const auto& guid = std::get<AssetGuid>(source);
    return Description{
        .resource = ModelAssetResource{guid, m_loading.modelShaderPath},
        .keyPrefix = "project/" + guid.text()
    };
}

Opt<ModelRef> SceneModelResources::findModel(
    const SceneResources& resources, const SceneResource& description
) {
    if (const auto* asset = std::get_if<ModelAssetResource>(&description)) {
        return resources.findModel(asset->guid);
    }
    const auto& primitive = std::get<PrimitiveResource>(description);
    for (const auto& [key, resource] : resources.descriptions()) {
        const auto* existing = std::get_if<PrimitiveResource>(&resource);
        if (existing && *existing == primitive) {
            const auto model = resources.model(key);
            log::expect(model);
            return *model;
        }
    }
    return {};
}

Str SceneModelResources::newKey(
    const SceneResources& resources, const Str& prefix
) {
    Str key = prefix;
    for (size_t suffix = 2; resources.descriptions().contains(key); ++suffix) {
        key = std::format("{}/{}", prefix, suffix);
    }
    return key;
}

}  // namespace sl::editor
