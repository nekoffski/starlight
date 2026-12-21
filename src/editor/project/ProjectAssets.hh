#pragma once

#include <QObject>
#include <kcore/io/FileSystem.hh>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "starlight/asset/AssetGuid.hh"

namespace sl::editor {
struct ProjectAsset {
    AssetGuid guid;
    Str path;
    AssetKind kind;
};

// One index per open project. Refresh invalidates views into the listing.
class ProjectAssets : public QObject {
    Q_OBJECT

   public:
    explicit ProjectAssets(kc::Path root) : m_root(std::move(root)) {}

    void refresh();
    static Str importFilter();
    Result<AssetGuid> importAsset(const kc::Path& source, const Str& folder);

    const auto& entries() const { return m_index.entries; }
    const auto& folders() const { return m_index.folders; }
    const auto& issues() const { return m_index.issues; }

    Opt<ProjectAsset> findByPath(const Str& path) const;
    Opt<ProjectAsset> findByGuid(const AssetGuid& guid) const;
    Result<kc::Path> resolve(const AssetGuid& guid, AssetKind expected) const;

   signals:
    void catalogChanged();

   private:
    struct Index {
        std::vector<ProjectAsset> entries;
        std::map<AssetGuid, size_t> byGuid;
        std::vector<Str> folders;
        std::vector<Str> issues;

        Opt<ProjectAsset> findByPath(const Str& path) const;
        Opt<ProjectAsset> findByGuid(const AssetGuid& guid) const;
    };

    static Opt<AssetKind> kindFor(const kc::Path& path);
    Index scanAndCreateMissingMetadata() const;
    void publish(Index index);

    Result<AssetGuid> importModel(const kc::Path& source, const Str& folder);
    Result<AssetGuid> importPanorama(const kc::Path& source, const Str& folder);
    Result<AssetGuid> registerExisting(const kc::Path& relative);
    Result<AssetGuid> finishImport(
        const kc::Path& path, AssetKind kind, std::vector<kc::Path>& created
    );
    Result<AssetGuid> rollbackImport(
        std::span<const kc::Path> created, const Error& error
    );

    kc::Path m_root;
    Index m_index;
};
}  // namespace sl::editor
