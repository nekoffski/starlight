#include "SceneResources.hh"

#include <format>
#include <set>

#include "starlight/renderer/sky/SkyboxDrawBuilder.hh"

namespace sl {
namespace {
const AssetGuid* resourceGuid(const SceneResource& resource) {
    if (const auto* model = std::get_if<ModelAssetResource>(&resource)) {
        return &model->guid;
    }
    if (const auto* panorama = std::get_if<PanoramaAssetResource>(&resource)) {
        return &panorama->guid;
    }
    return nullptr;
}
}  // namespace

bool SceneResources::isSkybox(const SceneResource& resource) {
    return std::holds_alternative<PanoramaResource>(resource) ||
           std::holds_alternative<PanoramaAssetResource>(resource);
}

Str SceneResources::availableKey(const Str& prefix) const {
    Str key = prefix;
    for (size_t suffix = 2; m_descriptions.contains(key); ++suffix) {
        key = std::format("{}/{}", prefix, suffix);
    }
    return key;
}

Result<void> SceneResources::LoadedEnvironment::validate() const {
    const auto snapshot = skybox.snapshot();
    if (not snapshot) {
        return Error::unexpected(snapshot.error());
    }
    const auto shader = skybox.shader.interface();
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    if (auto result = irradiance.validate(); not result) {
        return result;
    }
    return SkyboxDrawBuilder::validateShader(
        *snapshot, triangleLayout, *shader
    );
}

Result<const SceneResources::LoadedEnvironment*> SceneResources::environment(
    const Str& key
) const {
    const auto it = m_skyboxes.find(key);
    if (it != m_skyboxes.end()) {
        if (const auto* environment =
                std::get_if<LoadedEnvironment>(&it->second)) {
            return environment;
        }
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Unknown project panorama '{}'", key
    );
}

Result<const SceneResources::LoadedEnvironment*>
SceneResources::preparedEnvironment(
    const SceneResourceBatch& batch, const Str& key
) {
    if (batch.m_resources.m_descriptions.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Expected one project panorama"
        );
    }
    return batch.m_resources.environment(key);
}

Opt<Str> SceneResources::projectPanoramaKeyFor(const Skybox& sky) const {
    const auto key = keyFor(sky);
    if (key && std::holds_alternative<PanoramaAssetResource>(
                   m_descriptions.at(*key)
               )) {
        return *key;
    }
    return {};
}

void SceneResources::removePanorama(const Str& key) {
    m_skyboxes.erase(key);
    m_descriptions.erase(key);
}

const Skybox& SceneResources::skybox(const LoadedSkybox& value) {
    if (const auto* environment = std::get_if<LoadedEnvironment>(&value)) {
        return environment->skybox;
    }
    return std::get<Skybox>(value);
}

Result<SpecularEnvironment> SpecularEnvironmentAssets::snapshot() const {
    const auto cube = texture.handle();
    if (not cube) {
        return Error::unexpected(cube.error());
    }
    if (not texture.isCube()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Specular lighting requires a radiance cube"
        );
    }
    const auto sampling = sampler.handle();
    if (not sampling) {
        return Error::unexpected(sampling.error());
    }
    return SpecularEnvironment{.texture = *cube, .sampler = *sampling};
}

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
        if (const auto* guid = resourceGuid(resource)) {
            ids.insert(*guid);
        }
    }
    for (const auto& [key, resource] : descriptions) {
        if (key.empty() || m_descriptions.contains(key)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid or duplicate resource '{}'", key
            );
        }
        if (const auto* guid = resourceGuid(resource);
            guid && not ids.insert(*guid).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate asset GUID '{}' at '{}'", guid->text(), key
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

    for (const auto& [key, value] : batch.m_resources.m_skyboxes) {
        if (const auto* environment = std::get_if<LoadedEnvironment>(&value)) {
            if (const auto valid = environment->validate(); not valid) {
                return valid;
            }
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
    return SceneResources::skybox(it->second);
}

Opt<Str> SceneResources::findPanoramaKey(const AssetGuid& guid) const {
    for (const auto& [key, description] : m_descriptions) {
        const auto* asset = std::get_if<PanoramaAssetResource>(&description);
        if (asset && asset->guid == guid) {
            return key;
        }
    }
    return {};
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
        if (SceneResources::skybox(ref) == sky) {
            return key;
        }
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument,
        "Skybox has no scene resource description"
    );
}

}  // namespace sl
