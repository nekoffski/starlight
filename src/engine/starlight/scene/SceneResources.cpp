#include "SceneResources.hh"

#include <set>

namespace sl {

Result<SkyboxBackground> Skybox::snapshot() const {
    const auto cube = texture.handle();
    if (not cube) {
        return Error::unexpected(cube.error());
    }
    if (not texture.isCube()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Skybox requires a color cubemap"
        );
    }
    const auto sampling = sampler.handle();
    if (not sampling) {
        return Error::unexpected(sampling.error());
    }
    const auto program = shader.handle();
    if (not program) {
        return Error::unexpected(program.error());
    }
    const auto triangle = fullscreenTriangle.handle();
    if (not triangle) {
        return Error::unexpected(triangle.error());
    }
    return SkyboxBackground{
        .texture = *cube,
        .sampler = *sampling,
        .shader = *program,
        .fullscreenTriangle = *triangle,
    };
}

Result<void> SceneResources::validateAdditions(
    const SceneResourceDescriptions& descriptions
) const {
    std::set<AssetGuid> ids;
    for (const auto& [key, resource] : m_descriptions) {
        if (const auto* model = std::get_if<ModelAssetResource>(&resource)) {
            ids.insert(model->guid);
        }
    }
    for (const auto& [key, resource] : descriptions) {
        if (key.empty() || m_descriptions.contains(key)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid or duplicate resource '{}'", key
            );
        }
        if (const auto* model = std::get_if<ModelAssetResource>(&resource);
            model && not ids.insert(model->guid).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate model GUID '{}' at '{}'", model->guid.text(), key
            );
        }
    }
    return {};
}

Result<void> SceneResources::add(SceneResourceBatch&& batch) {
    if (auto result = validateAdditions(batch.m_resources.m_descriptions);
        not result) {
        return result;
    }
    for (const auto& [key, dependency] : batch.m_dependencies) {
        const auto model = m_models.find(key);
        if (model == m_models.end() || model->second != dependency) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Resource dependency '{}' does not match the loaded batch", key
            );
        }
    }

    m_descriptions.merge(batch.m_resources.m_descriptions);
    m_models.merge(batch.m_resources.m_models);
    m_skyboxes.merge(batch.m_resources.m_skyboxes);
    return {};
}

Result<ModelRef> SceneResources::model(const Str& key) const {
    const auto it = m_models.find(key);
    if (it == m_models.end()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown model '{}'", key
        );
    }
    return it->second;
}

Opt<ModelRef> SceneResources::findModel(const AssetGuid& guid) const {
    for (const auto& [key, description] : m_descriptions) {
        const auto* asset = std::get_if<ModelAssetResource>(&description);
        if (asset && asset->guid == guid) {
            return m_models.at(key);
        }
    }
    return {};
}

bool SceneResources::removeUnreferencedModel(const Str& key) {
    for (const auto& [name, description] : m_descriptions) {
        const auto* attachment = std::get_if<AttachmentResource>(&description);
        if (attachment &&
            (attachment->base == key || attachment->mesh == key)) {
            return false;
        }
    }
    m_models.erase(key);
    m_descriptions.erase(key);
    return true;
}

Result<Skybox> SceneResources::skybox(const Str& key) const {
    const auto it = m_skyboxes.find(key);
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
