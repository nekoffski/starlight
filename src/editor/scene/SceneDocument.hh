#pragma once

#include <QObject>
#include <QString>
#include <variant>

#include "SceneSession.hh"
#include "starlight/scene/SceneSerializer.hh"

namespace sl::editor {

class Project;
class ProjectScenes;
struct ProjectSceneEntry;
struct ProjectScenePath;

struct SceneDocumentRevision {
    u64 sceneRevision;
    Opt<Str> activePath;
    bool operator==(const SceneDocumentRevision&) const = default;
};

enum class UnsavedChanges { requireClean, discard };

struct SceneTransition {
    SceneDocumentRevision expected;
    UnsavedChanges changes{UnsavedChanges::requireClean};
};

struct SceneSaveDestination {
    Str path;
    SceneWriteMode mode;
};

using SceneRemovalDecision = std::variant<UnsavedChanges, SceneSaveDestination>;

// The project, scene catalog and live session outlive this document.
class SceneDocument : public QObject {
    Q_OBJECT

   public:
    SceneDocument(
        Project& project, ProjectScenes& scenes, SceneSession& session,
        SceneSerializer serializer
    );

    const Opt<Str>& activeScene() const { return m_activeScene; }
    bool isDirty() const { return m_savedRevision != m_session.revision(); }
    SceneDocumentRevision revision() const;
    Result<bool> containsActiveScene(const Str& entry) const;
    Result<void> restoreActiveScene();
    Result<void> newScene(SceneTransition transition);
    Result<void> openScene(const Str& path, SceneTransition transition);
    Result<void> save(const SceneDocumentRevision& expected);
    Result<void> saveAs(
        const SceneDocumentRevision& expected, SceneSaveDestination destination
    );
    Result<void> createFolder(const Str& path);
    Result<void> moveEntry(const Str& source, const Str& destination);
    Result<void> removeEntry(
        const ProjectSceneEntry& entry, const SceneDocumentRevision& expected,
        SceneRemovalDecision decision
    );
    Result<void> refreshScenes();
    Result<void> canClose(SceneTransition transition) const;
    void syncSettings();

   signals:
    void stateChanged();
    void settingsWriteFailed(const QString& message);

   private:
    enum class PreferenceWrite { always, ifChanged };
    Result<void> loadScene(
        const Str& path, SceneTransition transition, PreferenceWrite preference
    );
    Result<void> canStartOperation() const;
    Result<void> checkRevision(const SceneDocumentRevision& expected) const;
    Result<void> checkTransition(const SceneTransition& transition) const;
    Result<ProjectScenePath> writeScene(
        const SceneDocumentRevision& expected,
        const SceneSaveDestination& destination
    );
    void publishScene(SceneSession::PreparedScene prepared, Opt<Str> path);
    void writeSettings();

    Project& m_project;
    ProjectScenes& m_scenes;
    SceneSession& m_session;
    SceneSerializer m_serializer;
    Opt<Str> m_activeScene;
    u64 m_savedRevision;
    bool m_operationInProgress{};
    bool m_pendingSettings{};
};

}  // namespace sl::editor
