#pragma once

#include <QObject>
#include <expected>
#include <kcore/io/FileSystem.hh>
#include <vector>

#include "starlight/core/Error.hh"

namespace sl::editor {

struct ProjectScenePath {
    Str relative;
    kc::Path absolute;
};

struct ProjectSceneEntry {
    ProjectScenePath path;
    bool isFolder;
};

struct ProjectSceneMove {
    ProjectScenePath source;
    ProjectScenePath destination;
    Opt<Str> relocatedScene;
};

// Owns the project-relative path policy and the published scene catalog.
class ProjectScenes : public QObject {
    Q_OBJECT

   public:
    explicit ProjectScenes(kc::Path projectRoot);

    void refresh();
    const std::vector<Str>& folders() const { return m_folders; }
    const std::vector<Str>& entries() const { return m_entries; }
    const std::vector<Str>& issues() const { return m_issues; }

    Result<ProjectSceneEntry> entry(const Str& path) const;
    Result<ProjectSceneEntry> revalidate(
        const ProjectSceneEntry& expected
    ) const;
    Result<ProjectScenePath> resolveSceneFile(const Str& path) const;
    Result<ProjectScenePath> resolveSaveDestination(const Str& path) const;
    // Resolve the existing prefix of an associated scene, even if it is absent.
    Result<ProjectScenePath> resolveAssociatedScenePath(const Str& path) const;
    Result<Str> relativePath(const kc::Path& absolute) const;
    Result<bool> contains(const Str& entry, const Str& candidate) const;
    Result<bool> sceneFileExists(const Str& path) const;

    Result<void> createFolder(const Str& path);
    Result<ProjectSceneMove> move(
        const Str& source, const Str& destination,
        const Opt<Str>& associatedScene = {}
    );
    Result<void> remove(const ProjectSceneEntry& expected);

    const kc::Path& projectRoot() const { return m_root; }

   signals:
    void catalogChanged();

   private:
    enum class Missing { reject, leaf, any };
    using FileType = kc::FileInfo::Type;

    struct DirectoryEntry {
        Str name;
        Opt<FileType> type;
    };

    struct Entry {
        ProjectScenePath path;
        Opt<FileType> type;
    };

    static std::unexpected<Error> invalidPath(const Str& path);
    static Result<std::vector<Str>> pathSegments(const Str& path);
    static Result<std::vector<Str>> absoluteSegments(const kc::Path& path);
    static bool isSceneFile(const kc::Path& path);
    static bool isWithin(const Str& parent, const Str& path);
    static Result<DirectoryEntry> findEntry(
        const kc::Path& parent, const Str& name
    );
    static Result<kc::Path> resolveAbsoluteDirectory(
        const std::vector<Str>& parts
    );

    Result<Entry> resolve(const Str& path, Missing missing) const;
    Result<Entry> resolveSceneLocation(const Str& path) const;
    Result<Entry> manageableEntry(const Str& path) const;

    void scan(const ProjectScenePath& folder);

    kc::Path m_root;
    std::vector<Str> m_folders;
    std::vector<Str> m_entries;
    std::vector<Str> m_issues;
};

}  // namespace sl::editor
