#include "GltfFileReader.hh"

#include <algorithm>
#include <charconv>
#include <ranges>
#include <string_view>

namespace sl {
namespace {

Result<kc::Path> relativePath(fastgltf::URIView uri) {
    const auto encoded = uri.path();
    const bool plainPath =
        uri.valid() && not encoded.empty() && uri.string() == encoded;
    if (not plainPath) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "glTF sidecar URI requires a relative path"
        );
    }

    // fastgltf retains the raw URI. Validate the path after one decoding pass.
    Str decoded;
    decoded.reserve(encoded.size());
    for (u64 i = 0; i < encoded.size(); ++i) {
        if (encoded[i] != '%') {
            decoded.push_back(encoded[i]);
            continue;
        }

        const auto digits = encoded.substr(i + 1, 2);
        const auto* end = digits.data() + digits.size();
        u32 value = 0;
        const auto [next, error] =
            std::from_chars(digits.data(), end, value, 16);
        if (digits.size() != 2 || error != std::errc{} || next != end) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid percent escape in glTF sidecar URI"
            );
        }
        decoded.push_back(static_cast<char>(value));
        i += digits.size();
    }

    const bool hasControlByte = std::ranges::any_of(
        decoded, [](unsigned char byte) { return byte < 32 || byte == 127; }
    );
    const bool invalidPath = decoded.starts_with('/') || hasControlByte ||
                             decoded.find_first_of("\\:?#") != Str::npos;
    auto components = decoded | std::views::split('/');
    const bool traverses = std::ranges::any_of(components, [](auto component) {
        return std::ranges::equal(component, std::string_view{".."});
    });
    if (invalidPath || traverses) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid glTF sidecar path"
        );
    }
    return kc::Path{std::move(decoded)};
}

}  // namespace

Result<GltfFileBytes> GltfFileReader::readDocument() {
    return read(m_document, 1);
}

Result<GltfFileBytes> GltfFileReader::readSidecar(
    fastgltf::URIView uri, u64 minimumSize
) {
    const auto relative = sidecarPath(uri);
    if (not relative) {
        return Error::unexpected(relative.error());
    }
    return read(kc::Path::join(m_document.parent(), *relative), minimumSize);
}

Result<kc::Path> GltfFileReader::sidecarPath(fastgltf::URIView uri) const {
    if (not isJson()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "GLB requires embedded resources"
        );
    }
    const auto relative = relativePath(uri);
    if (not relative) {
        return Error::unexpected(relative.error());
    }

    const kc::FileSystem filesystem;
    for (auto parent = relative->parent(); not parent.str().empty();
         parent = parent.parent()) {
        const auto info =
            filesystem.info(kc::Path::join(m_document.parent(), parent));
        if (not info) {
            return Error::unexpected(info.error());
        }
        if (info->type != kc::FileInfo::Type::directory) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid directory in glTF path '{}'", relative->str()
            );
        }
    }
    return relative;
}

Result<GltfFileBytes> GltfFileReader::read(
    const kc::Path& path, u64 minimumSize
) {
    const kc::FileSystem filesystem;
    const auto info = filesystem.info(path);
    if (not info) {
        return Error::unexpected(info.error());
    }
    if (info->type != kc::FileInfo::Type::regular) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Expected a regular file: '{}'",
            path.str()
        );
    }
    if (info->size < minimumSize) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Truncated glTF file '{}'",
            path.str()
        );
    }
    if (info->size > m_remainingBytes) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "glTF exceeds the 64 MiB source byte limit while reading '{}'",
            path.str()
        );
    }

    auto file = filesystem.openFile(path, kc::FileMode::read);
    if (not file) {
        return Error::unexpected(file.error());
    }
    GltfFileBytes bytes(fastgltf::for_overwrite, info->size);
    BytesView remaining{reinterpret_cast<Byte*>(bytes.data()), bytes.size()};
    while (not remaining.empty()) {
        const auto count = (*file)->read(remaining);
        if (not count) {
            return Error::unexpected(count.error());
        }
        if (*count == 0) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Truncated glTF file '{}'",
                path.str()
            );
        }
        remaining = remaining.subspan(*count);
    }
    m_remainingBytes -= bytes.size();
    return bytes;
}

}  // namespace sl
