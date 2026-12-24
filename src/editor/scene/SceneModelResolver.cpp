#include "SceneModelResolver.hh"

#include <algorithm>
#include <functional>
#include <utility>
#include <variant>

#include "starlight/scene/SceneResourceLoader.hh"

namespace sl::editor {

Result<ModelResourceCandidate> SceneModelResolver::prepare(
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
            if (not m_loadContext.lookup) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Missing project asset lookup"
                );
            }
            const auto resolved = m_loadContext.lookup(*guid, AssetKind::model);
            if (not resolved) {
                return Error::unexpected(resolved.error());
            }
        }
        return ModelResourceCandidate{.key = *key, .model = *model};
    }

    const auto key = resources.availableKey(description->keyPrefix);
    // Both loading and reuse consult the same project lookup.
    AssetLookup lookup;
    if (m_loadContext.lookup) {
        lookup = std::cref(m_loadContext.lookup);
    }
    SceneResourceLoader loader{m_loadContext.assets, std::move(lookup)};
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

Opt<ModelSource> SceneModelResolver::sourceFor(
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

Result<SceneModelResolver::Description> SceneModelResolver::describe(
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
                    .shader = m_loadContext.modelShaderPath
                },
            .keyPrefix = Str{builtin->resourceKey}
        };
    }
    const auto& guid = std::get<AssetGuid>(source);
    return Description{
        .resource = ModelAssetResource{guid, m_loadContext.modelShaderPath},
        .keyPrefix = "project/" + guid.text()
    };
}

Opt<ModelRef> SceneModelResolver::findModel(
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

}  // namespace sl::editor
