#include "GltfLoader.hh"

#include <algorithm>
#include <cmath>
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <limits>
#include <ranges>
#include <string_view>
#include <unordered_map>

#include "starlight/geometry/GeometryDataBuilder.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/renderer/core/TransformParameters.hh"

namespace sl {
namespace {

namespace fg = fastgltf;

constexpr u64 maxFileBytes = 64 * 1024 * 1024;
constexpr u64 maxGeometryBytes = 128 * 1024 * 1024;
constexpr u64 maxNodes = 16384;
constexpr u64 maxPrimitives = 16384;
constexpr u64 glbHeaderAndChunkHeaderBytes = 20;

auto invalidGltf(std::string_view message) {
    return Error::unexpected(kc::ErrorCode::invalidArgument, "{}", message);
}

Result<Bytes> readGlb(const kc::Path& path) {
    const kc::FileSystem filesystem;
    const auto info = filesystem.info(path);
    if (not info) {
        return Error::unexpected(info.error());
    }

    const bool validFile = info->type == kc::FileInfo::Type::regular &&
                           info->size >= glbHeaderAndChunkHeaderBytes &&
                           info->size <= maxFileBytes;
    if (not validFile) {
        return invalidGltf(
            "GLB must be a regular file between 20 B and 64 MiB"
        );
    }

    auto file = filesystem.openFile(path, kc::FileMode::read);
    if (not file) {
        return Error::unexpected(file.error());
    }
    Bytes bytes(info->size);
    for (auto remaining = BytesView{bytes}; not remaining.empty();) {
        const auto count = (*file)->read(remaining);
        if (not count) {
            return Error::unexpected(count.error());
        }
        if (*count == 0) {
            return invalidGltf("Truncated GLB file");
        }
        remaining = remaining.subspan(*count);
    }

    // The total container length is a little-endian u32 at byte offset 8.
    u32 declaredSize = 0;
    for (u32 i = 0; i < sizeof(declaredSize); ++i) {
        declaredSize |= u32(bytes[8 + i]) << (8 * i);
    }
    if (declaredSize != bytes.size()) {
        return invalidGltf("GLB container length does not match the file size");
    }
    return bytes;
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
    if (asset.nodes.size() > maxNodes || asset.meshes.size() > maxNodes) {
        return invalidGltf("GLB exceeds the model node or mesh limit");
    }

    for (const auto& buffer : asset.buffers) {
        const auto* data = std::get_if<fg::sources::Array>(&buffer.data);
        if (not data || buffer.byteLength > data->bytes.size()) {
            return invalidGltf("GLB requires complete embedded buffers");
        }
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

const fg::Accessor* attribute(
    const fg::Asset& asset, const fg::Primitive& primitive,
    std::string_view name
) {
    const auto found = primitive.findAttribute(name);
    return found == primitive.attributes.end()
               ? nullptr
               : &asset.accessors[found->accessorIndex];
}

bool validAccessor(
    const fg::Asset& asset, const fg::Accessor& accessor, fg::AccessorType type
) {
    if (accessor.type != type || not accessor.bufferViewIndex) {
        return false;
    }

    // Document validation already checked these ranges. The readers also need
    // non-overlapping elements and aligned offsets, even at accessor offset 0.
    const auto& view = asset.bufferViews[*accessor.bufferViewIndex];
    const auto componentSize = fg::getComponentByteSize(accessor.componentType);
    const auto elementSize =
        fg::getElementByteSize(type, accessor.componentType);
    const auto offset = accessor.byteOffset + view.byteOffset;
    const auto stride = view.byteStride.value_or(elementSize);
    const bool vertexAligned = accessor.byteOffset % 4 == 0 && stride % 4 == 0;
    return accessor.byteOffset % componentSize == 0 &&
           offset % componentSize == 0 && stride >= elementSize &&
           (type == fg::AccessorType::Scalar || vertexAligned);
}

bool validFloatVector(const fg::Asset& asset, const fg::Accessor* accessor) {
    return accessor && accessor->componentType == fg::ComponentType::Float &&
           not accessor->normalized &&
           validAccessor(asset, *accessor, fg::AccessorType::Vec3);
}

bool validTexCoords(
    const fg::Asset& asset, const fg::Accessor& uv, u64 vertexCount
) {
    using enum fg::ComponentType;
    const bool validEncoding = uv.normalized
                                   ? uv.componentType == UnsignedByte ||
                                         uv.componentType == UnsignedShort
                                   : uv.componentType == Float;
    return validEncoding && uv.count == vertexCount &&
           validAccessor(asset, uv, fg::AccessorType::Vec2);
}

u32 reservedIndex(fg::ComponentType type) {
    using enum fg::ComponentType;
    switch (type) {
        case UnsignedByte:
            return std::numeric_limits<u8>::max();
        case UnsignedShort:
            return std::numeric_limits<u16>::max();
        case UnsignedInt:
            return std::numeric_limits<u32>::max();
        default:
            return 0;
    }
}

Result<GeometryData> decodePrimitive(
    const fg::Asset& asset, const fg::Primitive& primitive, u64 byteBudget
) {
    if (primitive.type != fg::PrimitiveType::Triangles ||
        not primitive.targets.empty()) {
        return invalidGltf("Model import supports static triangle lists");
    }
    const auto* positions = attribute(asset, primitive, "POSITION");
    const auto* normals = attribute(asset, primitive, "NORMAL");
    const auto* uv = attribute(asset, primitive, "TEXCOORD_0");
    if (not validFloatVector(asset, positions) ||
        not validFloatVector(asset, normals) ||
        positions->count != normals->count) {
        return invalidGltf(
            "glTF primitive requires matching float POSITION and NORMAL"
        );
    }
    const auto vertexCount = positions->count;
    if (uv && not validTexCoords(asset, *uv, vertexCount)) {
        return invalidGltf("Invalid glTF TEXCOORD_0");
    }

    const auto* indices = primitive.indicesAccessor
                              ? &asset.accessors[*primitive.indicesAccessor]
                              : nullptr;
    const auto indexCount = indices ? indices->count : vertexCount;
    const auto reserved = indices ? reservedIndex(indices->componentType) : 0;
    const bool invalidIndices =
        indices &&
        (reserved == 0 || indices->normalized ||
         not validAccessor(asset, *indices, fg::AccessorType::Scalar));
    if (invalidIndices || indexCount == 0 || indexCount % 3 != 0) {
        return invalidGltf("Invalid glTF triangle indices");
    }

    if (vertexCount > byteBudget / sizeof(Vertex3) ||
        indexCount >
            (byteBudget - vertexCount * sizeof(Vertex3)) / sizeof(u32)) {
        return invalidGltf("GLB exceeds the decoded geometry byte limit");
    }

    GeometryDataBuilder<Vertex3> builder;
    for (u64 i = 0; i < vertexCount; ++i) {
        const auto position =
            fg::getAccessorElement<fg::math::fvec3>(asset, *positions, i);
        const auto normal =
            fg::getAccessorElement<fg::math::fvec3>(asset, *normals, i);
        const auto coord =
            uv ? fg::getAccessorElement<fg::math::fvec2>(asset, *uv, i)
               : fg::math::fvec2{};
        const auto finite = [](auto value) { return std::isfinite(value); };
        const bool validVertex =
            fg::math::all(fg::math::transform(position, finite)) &&
            fg::math::all(fg::math::transform(normal, finite)) &&
            fg::math::all(fg::math::transform(coord, finite));
        if (not validVertex) {
            return invalidGltf("glTF vertex contains non-finite data");
        }
        builder.addVertex(
            Vec3f{position[0], position[1], position[2]},
            Vec3f{normal[0], normal[1], normal[2]}, Vec2f{coord[0], coord[1]}
        );
    }
    for (u64 i = 0; i < indexCount; ++i) {
        const auto index = indices
                               ? fg::getAccessorElement<u32>(asset, *indices, i)
                               : static_cast<u32>(i);
        if (index >= vertexCount || (indices && index == reserved)) {
            return invalidGltf(
                "glTF index is reserved or exceeds vertex count"
            );
        }
        builder.addIndex(index);
    }
    return builder.build();
}

struct PendingNode {
    u64 index;
    Opt<u32> parent;
    Mat4f parentToModel{1.0f};
};

Mat4f localTransform(const fg::Node& node) {
    const auto matrix = fg::getLocalTransformMatrix(node);
    Mat4f result{1.0f};
    for (int i = 0; i < result.length(); ++i) {
        const auto& column = matrix.col(i);
        result[i] = Vec4f{column[0], column[1], column[2], column[3]};
    }
    return result;
}

Result<std::vector<GltfNode>> decodeNodes(const fg::Asset& asset) {
    if (not asset.defaultScene && asset.scenes.size() != 1) {
        return invalidGltf("GLB requires a default scene or a single scene");
    }
    const auto scene = asset.defaultScene.value_or(0);
    if (scene >= asset.scenes.size()) {
        return invalidGltf("Invalid glTF default scene");
    }
    const auto& roots = asset.scenes[scene].nodeIndices;
    if (roots.size() > maxNodes) {
        return invalidGltf("GLB exceeds the model node limit");
    }

    std::vector<GltfNode> nodes;
    std::vector<bool> visited(asset.nodes.size());
    std::vector<PendingNode> pending;
    for (const auto root : roots | std::views::reverse) {
        pending.push_back({.index = root});
    }

    while (not pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        if (current.index >= visited.size() || visited[current.index]) {
            return invalidGltf("glTF scene must be a tree of valid nodes");
        }
        visited[current.index] = true;

        const auto& node = asset.nodes[current.index];
        if (not node.weights.empty()) {
            return invalidGltf("glTF morph weights are unsupported");
        }
        const auto local = localTransform(node);
        const auto toModel = current.parentToModel * local;
        if (not isFinite(toModel)) {
            return invalidGltf("glTF node transform is out of range");
        }

        const auto parentIndex = static_cast<u32>(nodes.size());
        GltfNode entry{
            .node = {
                .name = node.name,
                .parent = current.parent,
                .localToParent = local,
            },
        };
        if (node.meshIndex) {
            if (const auto r = TransformParameters::fromModelToWorld(toModel);
                not r) {
                return Error::unexpected(r.error());
            }
            entry.meshIndex = *node.meshIndex;
        }
        nodes.push_back(std::move(entry));
        if (node.children.size() > maxNodes - pending.size() - nodes.size()) {
            return invalidGltf("GLB exceeds the model node limit");
        }
        for (const auto child : node.children | std::views::reverse) {
            pending.push_back({child, parentIndex, toModel});
        }
    }
    return nodes;
}

Result<GltfMaterial> decodeMaterial(const fg::Asset& asset, u64 index) {
    if (index == asset.materials.size()) {
        return GltfMaterial{};
    }

    const auto& material = asset.materials[index];
    const auto& pbr = material.pbrData;
    const bool usesTextures =
        pbr.baseColorTexture || pbr.metallicRoughnessTexture ||
        material.normalTexture || material.occlusionTexture ||
        material.emissiveTexture;
    const bool emitsLight = material.emissiveFactor != fg::math::nvec3{0.0f};
    const bool supportedAppearance =
        material.alphaMode == fg::AlphaMode::Opaque &&
        not material.doubleSided && not usesTextures && not emitsLight;
    if (not supportedAppearance) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "glTF material {} ('{}') must use opaque single-sided factors only",
            index, material.name
        );
    }

    const auto inUnitRange = [](f32 value) {
        return value >= 0.0f && value <= 1.0f;
    };
    const auto& color = pbr.baseColorFactor;
    const bool validFactors =
        fg::math::all(fg::math::transform(color, inUnitRange)) &&
        inUnitRange(pbr.metallicFactor) && inUnitRange(pbr.roughnessFactor);
    if (not validFactors) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "glTF material {} ('{}') has factors outside [0, 1]", index,
            material.name
        );
    }

    return GltfMaterial{
        .baseColor = {color[0], color[1], color[2], color[3]},
        .metallic = pbr.metallicFactor,
        .roughness = pbr.roughnessFactor,
    };
}

Result<GltfModel> decodeModel(
    const fg::Asset& asset, GltfMaterialMode materialMode
) {
    auto nodes = decodeNodes(asset);
    if (not nodes) {
        return Error::unexpected(nodes.error());
    }

    std::vector<GltfMesh> meshes(asset.meshes.size());
    std::vector<GltfMaterial> materials;
    std::unordered_map<u64, u64> materialIndices;
    const u64 defaultMaterialIndex = asset.materials.size();
    u64 geometryBudget = maxGeometryBytes;
    u64 primitiveBudget = maxPrimitives;
    for (const auto& node : *nodes) {
        if (not node.meshIndex) {
            continue;
        }
        const auto& primitives = asset.meshes[*node.meshIndex].primitives;
        if (primitives.size() > primitiveBudget) {
            return invalidGltf("GLB exceeds the instantiated primitive limit");
        }
        primitiveBudget -= primitives.size();

        auto& mesh = meshes[*node.meshIndex];
        if (not mesh.primitives.empty()) {
            continue;
        }
        for (const auto& primitive : primitives) {
            auto geometry = decodePrimitive(asset, primitive, geometryBudget);
            if (not geometry) {
                return Error::unexpected(geometry.error());
            }
            geometryBudget -=
                geometry->vertexData.size() + geometry->indexData.size();

            GltfPrimitive part{.geometry = std::move(*geometry)};
            if (materialMode == GltfMaterialMode::authored) {
                if (primitive.findAttribute("COLOR_0") !=
                    primitive.attributes.end()) {
                    return invalidGltf(
                        "Authored glTF vertex colors are unsupported"
                    );
                }
                const auto source =
                    primitive.materialIndex.value_or(defaultMaterialIndex);
                const auto [it, inserted] =
                    materialIndices.try_emplace(source, materials.size());
                if (inserted) {
                    auto material = decodeMaterial(asset, source);
                    if (not material) {
                        return Error::unexpected(material.error());
                    }
                    materials.push_back(*material);
                }
                part.materialSlot = it->second;
            }
            mesh.primitives.push_back(std::move(part));
        }
    }

    if (primitiveBudget == maxPrimitives) {
        return invalidGltf("GLB scene contains no meshes");
    }
    return GltfModel{
        std::move(*nodes), std::move(meshes), std::move(materials)
    };
}

}  // namespace

Result<GltfModel> GltfLoader::load(
    const kc::Path& path, GltfMaterialMode materialMode
) {
    const auto bytes = readGlb(path);
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }
    auto input = fg::GltfDataBuffer::FromBytes(
        std::as_bytes(CBytesView{*bytes}).data(), bytes->size()
    );
    if (input.error() != fg::Error::None) {
        return invalidGltf(fg::getErrorMessage(input.error()));
    }

    fg::Parser parser;
    auto asset = parser.loadGltfBinary(input.get(), {});
    if (asset.error() != fg::Error::None) {
        return invalidGltf(fg::getErrorMessage(asset.error()));
    }
    if (const auto r = validateDocument(asset.get()); not r) {
        return Error::unexpected(r.error());
    }
    return decodeModel(asset.get(), materialMode);
}

}  // namespace sl
