#include "ProjectScenes.hh"

#include <algorithm>
#include <ranges>
#include <string_view>
#include <utility>

namespace sl::editor {
namespace {

constexpr std::string_view scenesDirectory = "scenes";

}  // namespace

std::unexpected<Error> ProjectScenes::invalidPath(const Str& path) {
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Invalid project scene path '{}'", path
    );
}

Result<std::vector<Str>> ProjectScenes::pathSegments(const Str& path) {
    std::vector<Str> parts;
    for (auto part : path | std::views::split('/')) {
        Str name(part.begin(), part.end());
        const bool invalidSegment = name.empty() || name == "." ||
                                    name == ".." || name.contains('\\') ||
                                    name.contains('\0');
        if (invalidSegment) {
            return invalidPath(path);
        }
        parts.push_back(std::move(name));
    }
    if (parts.empty()) {
        return invalidPath(path);
    }
    return parts;
}

Result<std::vector<Str>> ProjectScenes::absoluteSegments(const kc::Path& path) {
    if (not path.isAbsolute()) {
        return invalidPath(path.str());
    }
    if (path.str() == "/") {
        return std::vector<Str>{};
    }
    return pathSegments(path.str().substr(1));
}

bool ProjectScenes::isSceneFile(const kc::Path& path) {
    auto name = path.filenameWithExtension();
    std::ranges::transform(name, name.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return name != ".scene" && name.ends_with(".scene");
}

bool ProjectScenes::isWithin(const Str& parent, const Str& path) {
    return path == parent || path.starts_with(parent + "/");
}

// Resolve existing names using the filesystem's equivalence rules. Exact
// directory entries take priority over aliases, including distinct hard links.
Result<ProjectScenes::DirectoryEntry> ProjectScenes::findEntry(
    const kc::Path& parent, const Str& name
) {
    const kc::FileSystem fs;
    const auto path = kc::Path::join(parent, name);
    const auto info = fs.info(path);
    if (not info) {
        if (info.error().code() == kc::ErrorCode::fileNotFound) {
            return DirectoryEntry{name, {}};
        }
        return Error::unexpected(info.error());
    }
    if (info->type == FileType::symlink) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Symbolic links are not allowed in project scene paths: '{}'",
            path.str()
        );
    }

    const auto entries = fs.listEntries(parent);
    if (not entries) {
        return Error::unexpected(entries.error());
    }
    for (const auto& entry : *entries) {
        if (entry.filenameWithExtension() == name) {
            return DirectoryEntry{name, info->type};
        }
    }

    Opt<Str> resolved;
    for (const auto& entry : *entries) {
        const auto candidate = fs.info(entry);
        if (not candidate) {
            return Error::unexpected(candidate.error());
        }
        if (candidate->type != info->type) {
            continue;
        }
        const auto equivalent = fs.equivalent(path, entry);
        if (not equivalent) {
            return Error::unexpected(equivalent.error());
        }
        if (*equivalent) {
            if (resolved) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Ambiguous directory entry '{}'", path.str()
                );
            }
            resolved = entry.filenameWithExtension();
        }
    }
    if (not resolved) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError,
            "Directory entry '{}' changed during lookup", path.str()
        );
    }
    return DirectoryEntry{*resolved, info->type};
}

Result<kc::Path> ProjectScenes::resolveAbsoluteDirectory(
    const std::vector<Str>& parts
) {
    kc::Path directory{"/"};
    for (const auto& part : parts) {
        const auto entry = findEntry(directory, part);
        if (not entry) {
            return Error::unexpected(entry.error());
        }
        if (entry->type != FileType::directory) {
            return invalidPath(kc::Path::join(directory, part).str());
        }
        directory = kc::Path::join(directory, entry->name);
    }
    return directory;
}

ProjectScenes::ProjectScenes(kc::Path projectRoot)
    : m_root(std::move(projectRoot)) {}

Result<ProjectScenes::Entry> ProjectScenes::resolve(
    const Str& path, Missing missing
) const {
    const auto parts = pathSegments(path);
    if (not parts) {
        return Error::unexpected(parts.error());
    }
    const auto projectParts = absoluteSegments(m_root);
    if (not projectParts) {
        return invalidPath(m_root.str());
    }
    const auto root = resolveAbsoluteDirectory(*projectParts);
    if (not root) {
        return Error::unexpected(root.error());
    }

    const auto scenes = findEntry(*root, Str{scenesDirectory});
    if (not scenes) {
        return Error::unexpected(scenes.error());
    }
    const auto first = parts->front() == scenesDirectory
                           ? scenes
                           : findEntry(*root, parts->front());
    if (not first) {
        return Error::unexpected(first.error());
    }
    if (first->name != scenes->name ||
        (first->type && first->type != FileType::directory)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene path '{}' must be under the project's scenes directory", path
        );
    }

    if (not first->type && missing != Missing::any) {
        return Error::unexpected(
            kc::ErrorCode::fileNotFound,
            "Project scenes directory '{}' does not exist", first->name
        );
    }

    auto absolute = kc::Path::join(*root, first->name);
    auto relative = first->name;
    auto type = first->type;
    for (size_t i = 1; i < parts->size(); ++i) {
        const bool leaf = i + 1 == parts->size();
        const auto entry =
            type ? findEntry(absolute, (*parts)[i])
                 : Result<DirectoryEntry>{DirectoryEntry{(*parts)[i], {}}};
        if (not entry) {
            return Error::unexpected(entry.error());
        }
        if (not entry->type) {
            if (missing == Missing::reject ||
                (missing == Missing::leaf && not leaf)) {
                return Error::unexpected(
                    kc::ErrorCode::fileNotFound,
                    "Scene path '{}' does not exist", path
                );
            }
        } else if (not leaf && entry->type != FileType::directory) {
            return invalidPath(path);
        }
        relative += "/" + entry->name;
        absolute = kc::Path::join(absolute, entry->name);
        type = entry->type;
    }
    return Entry{{std::move(relative), std::move(absolute)}, type};
}

Result<ProjectScenePath> ProjectScenes::resolveSceneFile(
    const Str& path
) const {
    const auto entry = resolve(path, Missing::reject);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    if (entry->type != FileType::regular ||
        not isSceneFile(entry->path.absolute)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Expected a regular .scene file at '{}'", path
        );
    }
    return entry->path;
}

Result<ProjectScenePath> ProjectScenes::resolveSaveDestination(
    const Str& path
) const {
    const auto entry = resolve(path, Missing::leaf);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    if ((entry->type && entry->type != FileType::regular) ||
        not isSceneFile(entry->path.absolute)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Choose a .scene file destination within the scenes directory: "
            "'{}'",
            path
        );
    }
    return entry->path;
}

Result<Str> ProjectScenes::relativePath(const kc::Path& absolute) const {
    const auto parts = absoluteSegments(absolute);
    const auto projectParts = absoluteSegments(m_root);
    if (not parts || not projectParts ||
        parts->size() <= projectParts->size()) {
        return invalidPath(absolute.str());
    }

    const auto root = resolveAbsoluteDirectory(*projectParts);
    if (not root) {
        return Error::unexpected(root.error());
    }
    const std::vector<Str> prefix(
        parts->begin(), parts->begin() + projectParts->size()
    );
    const auto selectedRoot = resolveAbsoluteDirectory(prefix);
    if (not selectedRoot) {
        return Error::unexpected(selectedRoot.error());
    }
    if (selectedRoot->str() != root->str()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene path '{}' is outside the current project", absolute.str()
        );
    }

    Str relative;
    for (const auto& part : *parts | std::views::drop(projectParts->size())) {
        if (not relative.empty()) {
            relative += "/";
        }
        relative += part;
    }
    const auto entry = resolve(relative, Missing::leaf);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    return entry->path.relative;
}

Result<ProjectScenes::Entry> ProjectScenes::manageableEntry(
    const Str& path
) const {
    auto entry = resolve(path, Missing::reject);
    if (not entry) {
        return entry;
    }
    if (not entry->path.relative.contains('/') ||
        (entry->type != FileType::directory &&
         (entry->type != FileType::regular ||
          not isSceneFile(entry->path.absolute)))) {
        return invalidPath(path);
    }
    return entry;
}

Result<ProjectSceneEntry> ProjectScenes::entry(const Str& path) const {
    const auto resolved = manageableEntry(path);
    if (not resolved) {
        return Error::unexpected(resolved.error());
    }
    return ProjectSceneEntry{
        resolved->path, resolved->type == FileType::directory
    };
}

Result<ProjectSceneEntry> ProjectScenes::revalidate(
    const ProjectSceneEntry& expected
) const {
    auto current = entry(expected.path.relative);
    if (not current) {
        return current;
    }
    if (current->path.absolute.str() != expected.path.absolute.str()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene entry '{}' no longer identifies the selected path",
            expected.path.relative
        );
    }
    if (current->isFolder != expected.isFolder) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene entry '{}' changed between a file and a folder",
            expected.path.relative
        );
    }
    return current;
}

Result<bool> ProjectScenes::contains(
    const Str& entry, const Str& candidate
) const {
    const auto owner = resolve(entry, Missing::reject);
    if (not owner) {
        return Error::unexpected(owner.error());
    }
    const auto child = resolve(candidate, Missing::any);
    if (not child) {
        return Error::unexpected(child.error());
    }
    return isWithin(owner->path.relative, child->path.relative);
}

Result<ProjectScenes::Entry> ProjectScenes::resolveSceneLocation(
    const Str& path
) const {
    auto entry = resolve(path, Missing::any);
    if (not entry) {
        return entry;
    }
    if (not isSceneFile(entry->path.absolute) ||
        (entry->type && entry->type != FileType::regular)) {
        return invalidPath(path);
    }
    return entry;
}

Result<ProjectScenePath> ProjectScenes::resolveAssociatedScenePath(
    const Str& path
) const {
    const auto entry = resolveSceneLocation(path);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    return entry->path;
}

Result<bool> ProjectScenes::sceneFileExists(const Str& path) const {
    const auto entry = resolveSceneLocation(path);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    return entry->type.has_value();
}

Result<void> ProjectScenes::createFolder(const Str& path) {
    const auto entry = resolve(path, Missing::leaf);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    if (entry->type) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError,
            "A file or folder already exists at '{}'", path
        );
    }
    if (not entry->path.relative.contains('/')) {
        return invalidPath(path);
    }
    return kc::FileSystem{}.createDirectoryNew(entry->path.absolute);
}

Result<ProjectSceneMove> ProjectScenes::move(
    const Str& source, const Str& destination, const Opt<Str>& associatedScene
) {
    const auto from = manageableEntry(source);
    if (not from) {
        return Error::unexpected(from.error());
    }
    const auto to = resolve(destination, Missing::leaf);
    if (not to) {
        return Error::unexpected(to.error());
    }
    const auto leaf = kc::Path{destination}.filenameWithExtension();
    const auto parent = kc::Path{to->path.relative}.parent();
    ProjectScenePath newPath{
        kc::Path::join(parent, leaf).str(),
        kc::Path::join(to->path.absolute.parent(), leaf)
    };
    if (not newPath.relative.contains('/') ||
        (from->type == FileType::regular &&
         not isSceneFile(newPath.absolute))) {
        return invalidPath(destination);
    }

    const bool sameEntry = from->path.relative == to->path.relative;
    const bool destinationOccupied = to->type && not sameEntry;
    const bool pathUnchanged =
        sameEntry && newPath.relative == from->path.relative;
    const bool movesIntoSelf =
        not sameEntry && isWithin(from->path.relative, newPath.relative);
    if (destinationOccupied || pathUnchanged || movesIntoSelf) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Cannot move '{}' to '{}'", source,
            destination
        );
    }

    Opt<Str> relocatedScene;
    if (associatedScene) {
        const auto active = resolveAssociatedScenePath(*associatedScene);
        if (not active) {
            return Error::unexpected(active.error());
        }
        if (isWithin(from->path.relative, active->relative)) {
            relocatedScene =
                newPath.relative +
                active->relative.substr(from->path.relative.size());
        }
    }

    const kc::FileSystem fs;
    const auto moved =
        sameEntry ? fs.rename(from->path.absolute, newPath.absolute)
                  : fs.renameNoReplace(from->path.absolute, newPath.absolute);
    if (not moved) {
        return Error::unexpected(moved.error());
    }
    return ProjectSceneMove{
        from->path, std::move(newPath), std::move(relocatedScene)
    };
}

Result<void> ProjectScenes::remove(const ProjectSceneEntry& expected) {
    const auto entry = revalidate(expected);
    if (not entry) {
        return Error::unexpected(entry.error());
    }
    const kc::FileSystem fs;
    return expected.isFolder ? fs.removeAll(entry->path.absolute)
                             : fs.remove(entry->path.absolute);
}

void ProjectScenes::scan(const ProjectScenePath& folder) {
    m_folders.push_back(folder.relative);
    const kc::FileSystem fs;
    const auto children = fs.listEntries(folder.absolute);
    if (not children) {
        m_issues.push_back(children.error().message());
        return;
    }

    for (const auto& child : *children) {
        const auto info = fs.info(child);
        if (not info) {
            m_issues.push_back(info.error().message());
            continue;
        }

        const bool directory = info->type == FileType::directory;
        const bool scene =
            info->type == FileType::regular && isSceneFile(child);
        if (not directory && not scene) {
            continue;
        }

        const auto relative =
            folder.relative + "/" + child.filenameWithExtension();
        if (const auto segments = pathSegments(relative); not segments) {
            m_issues.push_back(segments.error().message());
            continue;
        }

        if (directory) {
            scan({relative, child});
        } else {
            m_entries.push_back(relative);
        }
    }
}

void ProjectScenes::refresh() {
    m_folders.clear();
    m_entries.clear();
    m_issues.clear();

    const auto root = resolve(Str{scenesDirectory}, Missing::reject);
    if (root) {
        scan(root->path);
    } else {
        m_issues.push_back(root.error().message());
    }
    std::ranges::sort(m_folders);
    std::ranges::sort(m_entries);
    emit catalogChanged();
}

}  // namespace sl::editor
