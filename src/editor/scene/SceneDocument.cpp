#include "SceneDocument.hh"

#include <QScopedValueRollback>
#include <memory>
#include <utility>
#include <variant>

#include "project/Project.hh"
#include "project/ProjectScenes.hh"

namespace sl::editor {

SceneDocument::SceneDocument(
    Project& project, ProjectScenes& scenes, SceneSession& session,
    SceneSerializer serializer
)
    : m_project(project),
      m_scenes(scenes),
      m_session(session),
      m_serializer(std::move(serializer)),
      m_savedRevision(session.revision()) {
    connect(
        &m_session, &SceneSession::sceneEdited, this,
        &SceneDocument::stateChanged
    );
}

SceneDocumentRevision SceneDocument::revision() const {
    return {m_session.revision(), m_activeScene};
}

Result<void> SceneDocument::canStartOperation() const {
    if (m_operationInProgress) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "A scene file operation is already in progress"
        );
    }
    return {};
}

Result<void> SceneDocument::checkRevision(
    const SceneDocumentRevision& expected
) const {
    if (expected != revision()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "The active scene changed during the operation"
        );
    }
    return {};
}

Result<void> SceneDocument::checkTransition(
    const SceneTransition& transition
) const {
    if (const auto valid = checkRevision(transition.expected); not valid) {
        return valid;
    }

    if (transition.changes == UnsavedChanges::requireClean && isDirty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "The scene has unsaved changes"
        );
    }
    return m_session.canReplaceScene();
}

Result<bool> SceneDocument::containsActiveScene(const Str& entry) const {
    if (not m_activeScene) {
        return false;
    }
    return m_scenes.contains(entry, *m_activeScene);
}

Result<void> SceneDocument::restoreActiveScene() {
    if (m_project.settingsReadError()) {
        return Error::unexpected(*m_project.settingsReadError());
    }
    if (not m_project.settings().activeScene) {
        return {};
    }
    return loadScene(
        *m_project.settings().activeScene, {revision()},
        PreferenceWrite::ifChanged
    );
}

Result<void> SceneDocument::newScene(SceneTransition transition) {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    if (const auto valid = checkTransition(transition); not valid) {
        return valid;
    }

    auto prepared = m_session.prepareReplacement(std::make_unique<Scene>());
    if (not prepared) {
        return Error::unexpected(prepared.error());
    }

    publishScene(std::move(*prepared), {});
    writeSettings();
    return {};
}

Result<void> SceneDocument::openScene(
    const Str& path, SceneTransition transition
) {
    return loadScene(path, transition, PreferenceWrite::always);
}

Result<void> SceneDocument::loadScene(
    const Str& path, SceneTransition transition, PreferenceWrite preference
) {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    if (const auto valid = checkTransition(transition); not valid) {
        return valid;
    }

    const auto file = m_scenes.resolveSceneFile(path);
    if (not file) {
        return Error::unexpected(file.error());
    }

    auto loaded = m_serializer.load(file->absolute);
    if (not loaded) {
        return Error::unexpected(loaded.error());
    }

    auto prepared = m_session.prepareReplacement(std::move(*loaded));
    if (not prepared) {
        return Error::unexpected(prepared.error());
    }

    // Resource loading can run a project lookup that edits the current scene.
    if (const auto valid = checkTransition(transition); not valid) {
        return valid;
    }

    publishScene(std::move(*prepared), file->relative);
    if (preference == PreferenceWrite::ifChanged &&
        m_project.settings().activeScene == m_activeScene) {
        m_pendingSettings = false;
    }
    writeSettings();
    return {};
}

Result<ProjectScenePath> SceneDocument::writeScene(
    const SceneDocumentRevision& expected,
    const SceneSaveDestination& destination
) {
    if (const auto valid = checkRevision(expected); not valid) {
        return Error::unexpected(valid.error());
    }

    const auto path = m_scenes.resolveSaveDestination(destination.path);
    if (not path) {
        return Error::unexpected(path.error());
    }

    if (const auto ready = m_session.canSerializeScene(); not ready) {
        return Error::unexpected(ready.error());
    }
    const auto saved = SceneSerializer::save(
        m_session.scene(), path->absolute, destination.mode
    );
    if (not saved) {
        return Error::unexpected(saved.error());
    }
    return path;
}

Result<void> SceneDocument::save(const SceneDocumentRevision& expected) {
    if (not m_activeScene) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Choose a destination for the untitled scene"
        );
    }
    return saveAs(expected, {*m_activeScene, SceneWriteMode::replace});
}

Result<void> SceneDocument::saveAs(
    const SceneDocumentRevision& expected, SceneSaveDestination destination
) {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    const auto saved = writeScene(expected, destination);
    if (not saved) {
        m_scenes.refresh();
        return Error::unexpected(saved.error());
    }

    m_savedRevision = expected.sceneRevision;
    const auto resolved = m_scenes.resolveSceneFile(saved->relative);
    m_activeScene = resolved ? resolved->relative : saved->relative;
    m_pendingSettings = true;

    m_scenes.refresh();
    emit stateChanged();
    writeSettings();

    if (not resolved) {
        return Error::unexpected(
            resolved.error().code(),
            "Saved '{}' but could not confirm its directory entry: {}",
            saved->relative, resolved.error().message()
        );
    }
    return {};
}

Result<void> SceneDocument::createFolder(const Str& path) {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    const auto result = m_scenes.createFolder(path);
    m_scenes.refresh();
    writeSettings();
    return result;
}

Result<void> SceneDocument::moveEntry(
    const Str& source, const Str& destination
) {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    const auto moved = m_scenes.move(source, destination, m_activeScene);
    if (not moved) {
        m_scenes.refresh();
        return Error::unexpected(moved.error());
    }

    Result<void> result;
    if (moved->relocatedScene) {
        auto remapped = *moved->relocatedScene;
        const auto resolved = m_scenes.resolveAssociatedScenePath(remapped);
        if (resolved) {
            remapped = resolved->relative;
        } else {
            result = Error::unexpected(
                resolved.error().code(),
                "Moved entry but could not confirm the active scene path '{}': "
                "{}",
                remapped, resolved.error().message()
            );
        }
        m_activeScene = std::move(remapped);
        m_pendingSettings = true;
    }

    m_scenes.refresh();
    emit stateChanged();
    writeSettings();
    return result;
}

Result<void> SceneDocument::removeEntry(
    const ProjectSceneEntry& entry, const SceneDocumentRevision& expected,
    SceneRemovalDecision decision
) {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    if (const auto valid = checkRevision(expected); not valid) {
        return valid;
    }

    const auto target = m_scenes.revalidate(entry);
    if (not target) {
        m_scenes.refresh();
        return Error::unexpected(target.error());
    }

    const auto& path = target->path.relative;
    const auto contains = containsActiveScene(path);
    if (not contains) {
        return Error::unexpected(contains.error());
    }

    Opt<SceneSession::PreparedScene> replacement;
    if (*contains) {
        const auto* changes = std::get_if<UnsavedChanges>(&decision);
        if (const auto valid = checkTransition(
                {expected, changes ? *changes : UnsavedChanges::discard}
            );
            not valid) {
            return valid;
        }

        auto prepared = m_session.prepareReplacement(std::make_unique<Scene>());
        if (not prepared) {
            return Error::unexpected(prepared.error());
        }
        replacement = std::move(*prepared);

        if (const auto* destination =
                std::get_if<SceneSaveDestination>(&decision)) {
            const auto inside = m_scenes.contains(path, destination->path);
            if (not inside) {
                return Error::unexpected(inside.error());
            }
            if (*inside) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Save As must preserve the scene outside the deletion "
                    "target"
                );
            }
            if (const auto copy = writeScene(expected, *destination);
                not copy) {
                m_scenes.refresh();
                return Error::unexpected(copy.error());
            }
        }
    } else if (std::holds_alternative<SceneSaveDestination>(decision)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "The deletion target does not contain the active scene"
        );
    }

    const auto removed = m_scenes.remove(*target);

    if (replacement) {
        const auto exists = m_scenes.sceneFileExists(*m_activeScene);
        if (not exists) {
            m_scenes.refresh();
            return Error::unexpected(
                exists.error().code(),
                "Could not determine whether the active scene survived "
                "deletion: {} {}",
                exists.error().message(),
                removed ? Str{} : removed.error().message()
            );
        }
        if (not *exists) {
            publishScene(std::move(*replacement), {});
            writeSettings();
            return removed;
        }
    }

    m_scenes.refresh();
    writeSettings();
    return removed;
}

Result<void> SceneDocument::refreshScenes() {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    m_scenes.refresh();
    writeSettings();
    return {};
}

void SceneDocument::publishScene(
    SceneSession::PreparedScene prepared, Opt<Str> path
) {
    m_session.publishReplacement(
        std::move(prepared),
        [&] {
            m_activeScene = std::move(path);
            m_savedRevision = m_session.revision();
            m_pendingSettings = true;
        },
        [this] {
            m_scenes.refresh();
            emit stateChanged();
        }
    );
}

Result<void> SceneDocument::canClose(SceneTransition transition) const {
    if (const auto available = canStartOperation(); not available) {
        return available;
    }
    return checkTransition(transition);
}

void SceneDocument::writeSettings() {
    if (not m_pendingSettings) {
        return;
    }
    const auto written = m_project.setActiveScene(m_activeScene);
    if (written) {
        m_pendingSettings = false;
    } else {
        emit settingsWriteFailed(
            QString::fromStdString(written.error().message())
        );
    }
}

void SceneDocument::syncSettings() {
    if (not canStartOperation()) {
        return;
    }
    const QScopedValueRollback operation(m_operationInProgress, true);
    writeSettings();
}

}  // namespace sl::editor
