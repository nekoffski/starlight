#pragma once

#include <QObject>
#include <kcore/io/FileSystem.hh>
#include <map>
#include <utility>
#include <vector>

#include "starlight/asset/AssetGuid.hh"

namespace sl::editor {
struct ProjectAsset {
    AssetGuid guid;
    Str path;
};

// One index per open project. Refresh invalidates views into the listing.
class ProjectAssets : public QObject {
    Q_OBJECT

   public:
    explicit ProjectAssets(kc::Path root) : m_root(std::move(root)) {}

    void refresh();
    Result<AssetGuid> importModel(const kc::Path& source, const Str& folder);

    const auto& entries() const { return m_index.entries; }
    const auto& folders() const { return m_index.folders; }
    const auto& issues() const { return m_index.issues; }

    Opt<ProjectAsset> findByPath(const Str& path) const;
    Opt<ProjectAsset> findByGuid(const AssetGuid& guid) const;
    Result<kc::Path> resolve(const AssetGuid& guid) const;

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

    Index scanAndCreateMissingMetadata() const;
    void publish(Index index);

    kc::Path m_root;
    Index m_index;
};
}  // namespace sl::editor
