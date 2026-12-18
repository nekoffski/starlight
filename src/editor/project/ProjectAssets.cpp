#include "ProjectAssets.hh"

#include <algorithm>
#include <format>
#include <kcore/Random.hh>
#include <kcore/io/FileSystem.hh>
#include <kcore/serialization/Json.hh>
#include <ranges>
#include <set>
#include <string_view>

#include "starlight/asset/loaders/GltfFiles.hh"

namespace sl::editor {
namespace {

using FileType = kc::FileInfo::Type;

bool modelFile(const kc::Path& file) {
    return file.endsWith(".glb") || file.endsWith(".gltf");
}

Result<void> writeNew(const kc::Path& path, std::string_view bytes) {
    auto file = kc::FileSystem{}.openFile(path, kc::FileMode::createNew);
    if (not file) {
        return Error::unexpected(file.error());
    }
    auto result = (*file)->write(
        {reinterpret_cast<const Byte*>(bytes.data()), bytes.size()}
    );
    auto closed = (*file)->close();
    if (result) {
        result = closed;
    }
    if (not result) {
        const auto removed = kc::FileSystem{}.remove(path);
        if (not removed) {
            return Error::unexpected(
                kc::ErrorCode::fileSystemError, "{}. Cleanup failed: {}",
                result.error().message(), removed.error().message()
            );
        }
    }
    return result;
}

Result<AssetGuid> createMetadata(const kc::Path& path) {
    Str text = kc::RandomEngine::get().uuid();
    std::erase(text, '-');
    auto guid = AssetGuid::parse(text);
    if (not guid) {
        return guid;
    }

    const kc::Json json = {
        {"version", 1},
        {"guid", text},
        {"importer", "gltf"},
        {"settings", kc::Json::object()}
    };
    auto written = writeNew(path, json.dump(2) + "\n");
    if (not written) {
        return Error::unexpected(written.error());
    }
    return guid;
}

Result<AssetGuid> readMetadata(const kc::Path& path) {
    const kc::FileSystem files;
    const auto status = files.info(path);
    if (not status) {
        return Error::unexpected(status.error());
    }
    if (status->type != FileType::regular) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError, "Expected a regular metadata file"
        );
    }

    auto bytes = files.readFile(path);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }

    std::set<Str> keys;
    bool duplicate = false;
    auto json = kc::Json::parse(
        *bytes,
        [&](int depth, kc::Json::parse_event_t event, kc::Json& value) {
            if (depth == 1 && event == kc::Json::parse_event_t::key &&
                not keys.insert(value.get<Str>()).second) {
                duplicate = true;
            }
            return true;
        },
        false
    );

    const bool invalid =
        duplicate || bytes->contains('\0') || not json.is_object() ||
        not json["version"].is_number_integer() || json["version"] != 1 ||
        json["importer"] != "gltf" || not json["settings"].is_object() ||
        not json["guid"].is_string();
    if (invalid) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid or unsupported model metadata"
        );
    }
    return AssetGuid::parse(json["guid"].get<Str>());
}

bool insideRoot(const kc::Path& relative) {
    if (relative.isAbsolute() || relative.str().contains('\0')) {
        return false;
    }
    return std::ranges::none_of(
        relative.str() | std::views::split('/'), [](auto part) {
            return std::ranges::equal(part, std::string_view{".."});
        }
    );
}

bool validFolder(const kc::Path& root, const kc::Path& relative) {
    if (not insideRoot(relative)) {
        return false;
    }

    const kc::FileSystem files;
    auto folder = relative;
    while (true) {
        const auto info = files.info(
            folder.str().empty() ? root : kc::Path::join(root, folder)
        );
        if (not info || info->type != FileType::directory) {
            return false;
        }
        if (folder.str().empty()) {
            return true;
        }
        folder = folder.parent();
    }
}

Result<void> requireMissing(const kc::Path& path) {
    const auto info = kc::FileSystem{}.info(path);
    if (info) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError, "Destination already exists: '{}'",
            path.str()
        );
    }
    if (info.error().code() != kc::ErrorCode::fileNotFound) {
        return Error::unexpected(info.error());
    }
    return {};
}
}  // namespace

ProjectAssets::Index ProjectAssets::scanAndCreateMissingMetadata() const {
    Index next;
    std::map<AssetGuid, std::vector<Str>> claims;
    std::vector<Str> missing;
    const auto record = [&](const Str& relative,
                            const Result<AssetGuid>& guid) {
        if (not guid) {
            next.issues.push_back(
                std::format("{}.meta: {}", relative, guid.error().message())
            );
        } else {
            claims[*guid].push_back(relative);
        }
    };

    const kc::FileSystem files;
    const auto scan = [&](auto& self, const kc::Path& folder) -> void {
        const auto entries = files.listEntries(folder);
        if (not entries) {
            next.issues.emplace_back(entries.error().message());
            return;
        }

        for (const auto& path : *entries) {
            const auto relative = path.lexicallyRelative(m_root).str();
            const auto status = files.info(path);
            if (not status) {
                next.issues.emplace_back(status.error().message());
            } else if (status->type == FileType::directory) {
                next.folders.push_back(relative);
                self(self, path);
            } else if (status->type == FileType::regular && modelFile(path)) {
                const auto meta = path + ".meta";
                const auto info = files.info(meta);
                if (not info &&
                    info.error().code() == kc::ErrorCode::fileNotFound) {
                    missing.push_back(relative);
                } else {
                    record(relative, readMetadata(meta));
                }
            }
        }
    };

    if (validFolder(m_root, {})) {
        scan(scan, m_root);
    } else {
        next.issues.push_back("Cannot open assets folder " + m_root.str());
    }

    // Finish enumeration before creating siblings in the scanned directories.
    for (const auto& relative : missing) {
        record(
            relative, createMetadata(kc::Path::join(m_root, relative) + ".meta")
        );
    }

    for (const auto& [guid, paths] : claims) {
        if (paths.size() == 1) {
            next.entries.push_back({guid, paths.front()});
        } else {
            for (const auto& path : paths) {
                next.issues.push_back(path + ": duplicate GUID " + guid.text());
            }
        }
    }

    std::ranges::sort(next.folders);
    std::ranges::sort(next.entries, {}, &ProjectAsset::path);
    for (size_t i = 0; i < next.entries.size(); ++i) {
        next.byGuid.emplace(next.entries[i].guid, i);
    }
    return next;
}

void ProjectAssets::publish(Index index) {
    m_index = std::move(index);
    emit catalogChanged();
}

void ProjectAssets::refresh() { publish(scanAndCreateMissingMetadata()); }

Opt<ProjectAsset> ProjectAssets::Index::findByGuid(
    const AssetGuid& guid
) const {
    auto it = byGuid.find(guid);
    if (it == byGuid.end()) {
        return {};
    }
    return entries[it->second];
}

Opt<ProjectAsset> ProjectAssets::Index::findByPath(const Str& path) const {
    auto it = std::ranges::lower_bound(entries, path, {}, &ProjectAsset::path);
    if (it == entries.end() || it->path != path) {
        return {};
    }
    return *it;
}

Opt<ProjectAsset> ProjectAssets::findByGuid(const AssetGuid& guid) const {
    return m_index.findByGuid(guid);
}

Opt<ProjectAsset> ProjectAssets::findByPath(const Str& path) const {
    return m_index.findByPath(path);
}

Result<kc::Path> ProjectAssets::resolve(const AssetGuid& guid) const {
    const auto entry = findByGuid(guid);
    if (not entry) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown project model '{}'",
            guid.text()
        );
    }

    const auto path = kc::Path::join(m_root, entry->path);
    const auto info = kc::FileSystem{}.info(path);
    if (not validFolder(m_root, kc::Path{entry->path}.parent()) || not info ||
        info->type != FileType::regular) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError,
            "Missing or unsafe project model '{}'", entry->path
        );
    }

    auto current = readMetadata(path + ".meta");
    if (not current || *current != guid) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Identity changed for '{}'. Refresh Assets.", entry->path
        );
    }
    return path;
}

Result<AssetGuid> ProjectAssets::importModel(
    const kc::Path& source, const Str& folder
) {
    const bool validSource =
        modelFile(source) && not source.str().contains('\0');
    if (not validSource || not validFolder(m_root, folder)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid model '{}' or destination '{}'", source.str(), folder
        );
    }

    const auto relative = source.normalized().lexicallyRelative(m_root);
    if (not relative.str().empty() && insideRoot(relative)) {
        auto next = scanAndCreateMissingMetadata();
        const auto entry = next.findByPath(relative.str());
        publish(std::move(next));
        if (entry) {
            return entry->guid;
        }
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Cannot register '{}'", source.str()
        );
    }

    const auto target = kc::Path::join(folder, source.filename());
    const auto destination = kc::Path::join(m_root, target);
    if (auto result = requireMissing(destination); not result) {
        return Error::unexpected(result.error());
    }

    auto files = GltfFiles::collect(source);
    if (not files) {
        return Error::unexpected(
            files.error().code(), "Cannot import '{}': {}", source.str(),
            files.error().message()
        );
    }

    // createDirectory also succeeds for existing directories. Recheck after
    // reading the source.
    const kc::FileSystem filesystem;
    if (auto result = requireMissing(destination); not result) {
        return Error::unexpected(result.error());
    }
    if (auto result = filesystem.createDirectory(destination); not result) {
        return Error::unexpected(result.error());
    }

    std::vector<kc::Path> created{destination};
    const auto rollback = [&](const Error& error) -> Result<AssetGuid> {
        Str failures;
        for (const auto& path : created | std::views::reverse) {
            if (auto removed = filesystem.remove(path); not removed) {
                failures += std::format(
                    ". Cleanup failed: {}", removed.error().message()
                );
            }
        }
        refresh();
        return Error::unexpected(
            error.code(), "{}{}", error.message(), failures
        );
    };

    std::set<Str> directories;
    for (const auto& [name, bytes] : *files) {
        const auto parent = kc::Path{name}.parent();
        auto directory = destination;
        for (const auto part : parent.str() | std::views::split('/')) {
            directory =
                kc::Path::join(directory, Str{part.begin(), part.end()});
            if (directories.insert(directory.str()).second) {
                if (auto result = requireMissing(directory); not result) {
                    return rollback(result.error());
                }
                if (auto result = filesystem.createDirectory(directory);
                    not result) {
                    return rollback(result.error());
                }
                created.push_back(directory);
            }
        }

        if (not validFolder(destination, parent)) {
            return rollback(
                Error{
                    kc::ErrorCode::fileSystemError, "Unsafe destination '{}'",
                    directory.str()
                }
            );
        }
        const auto file = kc::Path::join(destination, name);
        auto result = writeNew(file, bytes);
        if (not result) {
            return rollback(result.error());
        }
        created.push_back(file);
    }

    const auto path =
        kc::Path::join(destination, source.filenameWithExtension());
    const auto meta = path + ".meta";
    auto guid = createMetadata(meta);
    if (not guid) {
        return rollback(guid.error());
    }
    created.push_back(meta);

    auto next = scanAndCreateMissingMetadata();
    const auto entry = next.findByGuid(*guid);
    if (not entry || entry->path != path.lexicallyRelative(m_root).str()) {
        auto failure = rollback(
            Error{
                kc::ErrorCode::fileSystemError, "Cannot register '{}'",
                path.str()
            }
        );
        return failure;
    }
    publish(std::move(next));
    return guid;
}
}  // namespace sl::editor
