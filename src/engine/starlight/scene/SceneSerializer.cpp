#include "SceneSerializer.hh"

#include <memory>
#include <string>
#include <utility>
#include <variant>

#include "SceneComponentPersistence.hh"
#include "SceneResourceFields.hh"
#include "files/SceneField.hh"
#include "files/SceneFileFormat.hh"

namespace sl {
namespace {

using namespace details;
constexpr i64 sceneVersion = 2;

}  // namespace

Result<std::unique_ptr<Scene>> SceneSerializer::restore(
    const SceneValue& value
) const {
    Result<void> status;
    const SceneField root{value, status, "scene"};
    root.rejectUnknownFields(
        {"version", "entities", "resources", "background", "diffuseIrradiance"}
    );
    const auto version = root["version"].integer();
    if (version != 1 && version != sceneVersion) {
        root["version"].fail("Unsupported scene version");
    }
    if (not status) {
        return Error::unexpected(status.error());
    }

    SceneResourceDescriptions resources;
    if (root.has("resources")) {
        resources = SceneResourceFields::read(root["resources"]);
    }

    Opt<Str> sky;
    if (root.has("background")) {
        const auto background = root["background"];
        background.rejectUnknownFields({"skybox"});
        sky = background["skybox"].text();
        const auto it = resources.find(*sky);
        if (it == resources.end() || not SceneResources::isSkybox(it->second)) {
            background.fail("Unknown skybox " + *sky);
        }
    }

    DiffuseIrradiance irradiance;
    if (root.has("diffuseIrradiance")) {
        const auto field = root["diffuseIrradiance"];
        size_t i = 0;
        for (const auto& item : field.array(irradiance.coefficients.size())) {
            irradiance.coefficients[i] =
                field.child(item, std::to_string(i)).vec3();
            ++i;
        }
    }

    const auto& entities = root["entities"].array();
    if (not status) {
        return Error::unexpected(status.error());
    }

    auto scene = std::make_unique<Scene>();
    if (auto r = SceneComponentPersistence::restoreEntities(
            *scene, m_loader ? &*m_loader : nullptr, std::move(resources),
            entities, version
        );
        not r) {
        return Error::unexpected(r.error());
    }

    if (sky) {
        const auto& description = scene->resources().descriptions().at(*sky);
        if (std::holds_alternative<PanoramaAssetResource>(description)) {
            auto result =
                scene->replaceEnvironment(*sky, DisplacedEnvironment::retain);
            if (not result) {
                return Error::unexpected(result.error());
            }
        } else {
            const auto box = scene->resources().skybox(*sky);
            if (not box) {
                return Error::unexpected(box.error());
            }
            if (auto result = scene->setSkybox(*box); not result) {
                return Error::unexpected(result.error());
            }
        }
    }
    if (root.has("diffuseIrradiance") || not scene->usesPanoramaLighting()) {
        if (auto result = scene->setDiffuseIrradiance(irradiance); not result) {
            return Error::unexpected(result.error());
        }
    }
    return scene;
}

Result<SceneValue> SceneSerializer::capture(const Scene& scene) {
    auto entities = SceneComponentPersistence::captureEntities(scene);
    if (not entities) {
        return Error::unexpected(entities.error());
    }
    SceneObject root;
    root.emplace("version", sceneVersion);
    root.emplace("entities", std::move(*entities));
    root.emplace(
        "resources",
        SceneResourceFields::write(scene.resources().descriptions())
    );
    if (const auto* sky = std::get_if<Skybox>(&scene.background())) {
        const auto key = scene.resources().keyFor(*sky);
        if (not key) {
            return Error::unexpected(key.error());
        }
        root.emplace("background", SceneObject{{"skybox", *key}});
    }
    if (not scene.usesPanoramaLighting()) {
        SceneArray coefficients;
        for (const auto& coefficient : scene.diffuseIrradiance().coefficients) {
            coefficients.push_back(SceneField::encode(coefficient));
        }
        root.emplace("diffuseIrradiance", std::move(coefficients));
    }
    return root;
}

std::unexpected<Error> SceneSerializer::fileError(
    const kc::Path& path, const Error& error
) {
    return Error::unexpected(
        error.code(), "Scene '{}': {}", path.str(), error.message()
    );
}

bool SceneSerializer::isOnEngineThread() const {
    return m_thread == std::this_thread::get_id() &&
           (not m_loader || m_loader->isOnEngineThread());
}

Result<std::unique_ptr<Scene>> SceneSerializer::load(
    const kc::Path& path
) const {
    if (not isOnEngineThread()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene '{}' requires the engine thread", path.str()
        );
    }
    const auto format = details::SceneFileFormat::forPath(path);
    if (not format) {
        return Error::unexpected(format.error());
    }
    const auto value = format->read(path);
    if (not value) {
        return fileError(path, value.error());
    }
    auto scene = restore(*value);
    if (not scene) {
        return fileError(path, scene.error());
    }
    return scene;
}

Result<void> SceneSerializer::save(
    const Scene& scene, const kc::Path& path, SceneWriteMode mode
) {
    if (not scene.isOnEngineThread()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene '{}' requires the engine thread", path.str()
        );
    }
    const auto format = details::SceneFileFormat::forPath(path);
    if (not format) {
        return Error::unexpected(format.error());
    }
    const auto value = capture(scene);
    if (not value) {
        return fileError(path, value.error());
    }
    const auto result = format->write(path, *value, mode);
    if (not result) {
        return fileError(path, result.error());
    }
    return {};
}

}  // namespace sl
