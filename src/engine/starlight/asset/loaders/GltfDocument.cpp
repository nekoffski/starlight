#include "GltfDocument.hh"

#include <algorithm>
#include <fastgltf/core.hpp>

#include "GltfFiles.hh"

namespace sl {
namespace {
namespace fg = fastgltf;
constexpr u64 glbHeaderAndChunkHeaderBytes = 20;

auto invalidGltf(std::string_view message) {
    return Error::unexpected(kc::ErrorCode::invalidArgument, "{}", message);
}

Result<void> validateGlbLength(std::span<const std::byte> bytes) {
    if (bytes.size() < glbHeaderAndChunkHeaderBytes) {
        return invalidGltf("Truncated GLB header");
    }

    // The total container length is a little-endian u32 at byte offset 8.
    u32 declaredSize = 0;
    for (u32 i = 0; i < sizeof(declaredSize); ++i) {
        declaredSize |= std::to_integer<u32>(bytes[8 + i]) << (8 * i);
    }
    if (declaredSize != bytes.size()) {
        return invalidGltf("GLB container length does not match the file size");
    }
    return {};
}

Result<void> validateDocument(const fg::Asset& asset) {
    if (asset.assetInfo.version != fg::Version{2, 0}) {
        return invalidGltf("Model import requires glTF 2.0");
    }
    if (not asset.extensionsUsed.empty() ||
        not asset.extensionsRequired.empty()) {
        return invalidGltf(
            "Model import supports core glTF without extensions"
        );
    }
    if (not asset.animations.empty() || not asset.skins.empty()) {
        return invalidGltf("Model import supports static meshes");
    }
    if (asset.nodes.size() > GltfDocument::maxNodes ||
        asset.meshes.size() > GltfDocument::maxNodes) {
        return invalidGltf("glTF exceeds the model node or mesh limit");
    }

    for (const auto& view : asset.bufferViews) {
        if (view.bufferIndex >= asset.buffers.size()) {
            return invalidGltf("Invalid glTF buffer view");
        }
        const auto length = asset.buffers[view.bufferIndex].byteLength;
        if (view.byteOffset > length ||
            view.byteLength > length - view.byteOffset) {
            return invalidGltf("glTF buffer view exceeds its declared buffer");
        }
    }
    if (std::ranges::any_of(asset.accessors, [](const auto& accessor) {
            return accessor.sparse.has_value();
        })) {
        return invalidGltf("Sparse glTF accessors are unsupported");
    }

    if (const auto r = fg::validate(asset); r != fg::Error::None) {
        return invalidGltf(fg::getErrorMessage(r));
    }
    return {};
}

}  // namespace

Result<fg::Asset> GltfDocument::parse(const GltfFileBytes& bytes, bool json) {
    if (not json) {
        if (const auto r = validateGlbLength(bytes); not r) {
            return Error::unexpected(r.error());
        }
    }
    auto input = fg::GltfDataBuffer::FromBytes(bytes.data(), bytes.size());
    if (input.error() != fg::Error::None) {
        return invalidGltf(fg::getErrorMessage(input.error()));
    }

    fg::Parser parser;
    auto asset = json ? parser.loadGltfJson(input.get(), {})
                      : parser.loadGltfBinary(input.get(), {});
    if (asset.error() != fg::Error::None) {
        return invalidGltf(fg::getErrorMessage(asset.error()));
    }
    if (const auto r = validateDocument(asset.get()); not r) {
        return Error::unexpected(r.error());
    }

    return std::move(asset.get());
}

Result<GltfFiles::Files> GltfFiles::collect(const kc::Path& path) {
    GltfFileReader reader{path};
    auto bytes = reader.readDocument();
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }
    auto doc = GltfDocument::parse(*bytes, reader.isJson());
    if (not doc) {
        return Error::unexpected(doc.error());
    }
    const auto binary = [](const GltfFileBytes& data) {
        return Str{reinterpret_cast<const char*>(data.data()), data.size()};
    };
    Files files;
    const auto add = [&](const auto& data, u64 minimum) -> Result<void> {
        const auto* sidecar = std::get_if<fg::sources::URI>(&data);
        if (not sidecar) {
            return {};
        }
        auto relative = reader.sidecarPath(*sidecar->uri);
        if (not relative) {
            return Error::unexpected(relative.error());
        }
        const auto name = relative->normalized().str();
        if (auto it = files.find(name); it != files.end()) {
            if (it->second.size() < minimum) {
                return invalidGltf("Truncated shared glTF dependency");
            }
            return {};
        }
        auto content = reader.readSidecar(*sidecar->uri, minimum);
        if (not content) {
            return Error::unexpected(content.error());
        }
        files.emplace(name, binary(*content));
        return {};
    };
    for (const auto& buffer : doc->buffers) {
        if (auto result = add(buffer.data, buffer.byteLength); not result) {
            return Error::unexpected(result.error());
        }
    }
    for (const auto& image : doc->images) {
        if (auto result = add(image.data, 1); not result) {
            return Error::unexpected(result.error());
        }
    }
    const auto name = path.filenameWithExtension();
    if (not files.emplace(name, binary(*bytes)).second) {
        return invalidGltf("glTF document conflicts with dependency");
    }
    return files;
}
}  // namespace sl
