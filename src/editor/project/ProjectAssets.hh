#pragma once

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
class ProjectAssets {
   public:
    explicit ProjectAssets(kc::Path root) : m_root(std::move(root)) {}
    void refresh();
    Result<AssetGuid> importModel(const kc::Path& source, const Str& folder);
    const auto& entries() const { return m_entries; }
    const auto& folders() const { return m_folders; }
    const auto& issues() const { return m_issues; }
    Opt<ProjectAsset> findByPath(const Str& path) const;
    Opt<ProjectAsset> findByGuid(const AssetGuid& guid) const;
    Result<kc::Path> resolve(const AssetGuid& guid) const;

   private:
    kc::Path m_root;
    std::vector<ProjectAsset> m_entries;
    std::map<AssetGuid, size_t> m_byGuid;
    std::vector<Str> m_folders;
    std::vector<Str> m_issues;
};
}  // namespace sl::editor
