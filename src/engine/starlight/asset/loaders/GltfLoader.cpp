#include "GltfLoader.hh"

#include <algorithm>
#include <cmath>
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <limits>
#include <ranges>
#include <string_view>
#include <unordered_map>

#include "GltfFileReader.hh"
#include "ImageLoader.hh"
#include "starlight/geometry/GeometryDataBuilder.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/renderer/core/TransformParameters.hh"

namespace sl {
namespace {

namespace fg = fastgltf;

constexpr u64 maxGeometryBytes = 128 * 1024 * 1024;
constexpr u64 maxImageBytes = 128 * 1024 * 1024;
constexpr u64 maxNodes = 16384;
constexpr u64 maxPrimitives = 16384;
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
    if (asset.nodes.size() > maxNodes || asset.meshes.size() > maxNodes) {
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

Result<fg::Asset> resolveBuffers(fg::Asset asset, GltfFileReader& files) {
    for (auto& buffer : asset.buffers) {
        if (const auto* sidecar = std::get_if<fg::sources::URI>(&buffer.data)) {
            auto bytes = files.readSidecar(*sidecar->uri, buffer.byteLength);
            if (not bytes) {
                return Error::unexpected(
                    bytes.error().code(), "glTF buffer URI '{}': {}",
                    sidecar->uri->string(), bytes.error().message()
                );
            }
            buffer.data = fg::sources::Array{std::move(*bytes)};
        }

        const auto* data = std::get_if<fg::sources::Array>(&buffer.data);
        if (not data || buffer.byteLength > data->bytes.size()) {
            return invalidGltf("glTF requires complete buffer data");
        }
    }
    return asset;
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
        return invalidGltf("glTF exceeds the decoded geometry byte limit");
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
        return invalidGltf("glTF requires a default scene or a single scene");
    }
    const auto scene = asset.defaultScene.value_or(0);
    if (scene >= asset.scenes.size()) {
        return invalidGltf("Invalid glTF default scene");
    }
    const auto& roots = asset.scenes[scene].nodeIndices;
    if (roots.size() > maxNodes) {
        return invalidGltf("glTF exceeds the model node limit");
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
            return invalidGltf("glTF exceeds the model node limit");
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
    const bool usesOtherMaps =
        pbr.metallicRoughnessTexture || material.normalTexture ||
        material.occlusionTexture || material.emissiveTexture;
    const bool emitsLight = material.emissiveFactor != fg::math::nvec3{0.0f};
    const bool supportedAppearance =
        material.alphaMode == fg::AlphaMode::Opaque &&
        not material.doubleSided && not usesOtherMaps && not emitsLight;
    if (not supportedAppearance) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "glTF material {} ('{}') must be opaque and single-sided, with "
            "only a base-color texture and no emission",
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

Result<SamplerDescription> baseColorSampler(const fg::Sampler& sampler) {
    using enum fg::Filter;
    const auto min = sampler.minFilter.value_or(Linear);
    const auto mag = sampler.magFilter.value_or(Linear);
    // With one mip level, glTF uses the filter within the base level.
    const bool linear =
        mag == Linear && (min == Linear || min == LinearMipMapNearest ||
                          min == LinearMipMapLinear);
    const bool nearest =
        mag == Nearest && (min == Nearest || min == NearestMipMapNearest ||
                           min == NearestMipMapLinear);
    const bool supportedWrap = sampler.wrapS == sampler.wrapT &&
                               (sampler.wrapS == fg::Wrap::Repeat ||
                                sampler.wrapS == fg::Wrap::ClampToEdge);
    if (not supportedWrap || (not linear && not nearest)) {
        return invalidGltf("Unsupported glTF base-color sampler");
    }

    return SamplerDescription{
        .filter = linear ? TextureFilter::linear : TextureFilter::nearest,
        .addressMode = sampler.wrapS == fg::Wrap::Repeat
                           ? TextureAddressMode::repeat
                           : TextureAddressMode::clampToEdge,
    };
}

Result<TextureUploadData> decodeImageBytes(
    std::span<const std::byte> encoded, fg::MimeType mime, u64 byteBudget
) {
    const CBytesView bytes{
        reinterpret_cast<const Byte*>(encoded.data()), encoded.size()
    };
    switch (mime) {
        case fg::MimeType::PNG:
            return ImageLoader::decode(bytes, ImageFormat::png, byteBudget);
        case fg::MimeType::JPEG:
            return ImageLoader::decode(bytes, ImageFormat::jpeg, byteBudget);
        case fg::MimeType::None:
            return ImageLoader::decode(bytes, byteBudget);
        default:
            return invalidGltf(
                "Base-color image MIME type must be PNG or JPEG"
            );
    }
}

Result<TextureUploadData> decodeBaseColorImage(
    const fg::Asset& asset, u64 index, GltfFileReader& files, u64 byteBudget
) {
    const auto& image = asset.images[index].data;
    if (const auto* source = std::get_if<fg::sources::BufferView>(&image)) {
        if (source->mimeType == fg::MimeType::None) {
            return invalidGltf(
                "Base-color image MIME type must be PNG or JPEG"
            );
        }

        const auto encoded =
            fg::DefaultBufferDataAdapter{}(asset, source->bufferViewIndex);
        return decodeImageBytes(encoded, source->mimeType, byteBudget);
    }

    if (const auto* sidecar = std::get_if<fg::sources::URI>(&image)) {
        const auto bytes = files.readSidecar(*sidecar->uri);
        if (not bytes) {
            return Error::unexpected(
                bytes.error().code(), "glTF image URI '{}': {}",
                sidecar->uri->string(), bytes.error().message()
            );
        }
        return decodeImageBytes(*bytes, sidecar->mimeType, byteBudget);
    }

    return invalidGltf("Base-color image requires a buffer view or sidecar");
}

class MaterialDecoder {
   public:
    explicit MaterialDecoder(const fg::Asset& asset, GltfFileReader& files)
        : m_asset(asset), m_files(files) {}

    Result<u64> slotFor(const fg::Primitive& primitive) {
        if (primitive.findAttribute("COLOR_0") != primitive.attributes.end()) {
            return invalidGltf("Authored glTF vertex colors are unsupported");
        }

        const auto source =
            primitive.materialIndex.value_or(m_asset.materials.size());
        const fg::TextureInfo* texture = nullptr;
        if (source < m_asset.materials.size()) {
            const auto& info =
                m_asset.materials[source].pbrData.baseColorTexture;
            if (info) {
                texture = &*info;
            }
        }
        if (texture) {
            const bool usesUv0 = texture->texCoordIndex == 0 &&
                                 primitive.findAttribute("TEXCOORD_0") !=
                                     primitive.attributes.end();
            if (not usesUv0) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "glTF material {} requires TEXCOORD_0 for base color",
                    source
                );
            }
        }

        const auto [it, inserted] =
            m_materialSlots.try_emplace(source, m_materials.entries.size());
        if (inserted) {
            auto material = decodeMaterial(m_asset, source);
            if (not material) {
                return Error::unexpected(material.error());
            }
            const auto slots = baseColorSlots(texture);
            if (not slots) {
                return Error::unexpected(
                    slots.error().code(), "glTF material {}: {}", source,
                    slots.error().message()
                );
            }
            material->textureSlot = slots->texture;
            material->samplerSlot = slots->sampler;
            m_materials.entries.push_back(*material);
        }
        return it->second;
    }

    GltfMaterials takeMaterials() { return std::move(m_materials); }

   private:
    struct BaseColorSlots {
        u64 texture;
        u64 sampler;
    };

    Result<BaseColorSlots> baseColorSlots(const fg::TextureInfo* info) {
        auto imageIndex = m_asset.images.size();
        const fg::Sampler defaultSampler;
        const auto* sourceSampler = &defaultSampler;
        if (info) {
            if (info->textureIndex >= m_asset.textures.size()) {
                return invalidGltf("Invalid glTF base-color texture index");
            }
            const auto& texture = m_asset.textures[info->textureIndex];
            if (not texture.imageIndex ||
                *texture.imageIndex >= m_asset.images.size()) {
                return invalidGltf("Invalid glTF base-color image index");
            }
            imageIndex = *texture.imageIndex;
            if (texture.samplerIndex) {
                if (*texture.samplerIndex >= m_asset.samplers.size()) {
                    return invalidGltf("Invalid glTF base-color sampler index");
                }
                sourceSampler = &m_asset.samplers[*texture.samplerIndex];
            }
        }

        const auto sampler = baseColorSampler(*sourceSampler);
        if (not sampler) {
            return Error::unexpected(sampler.error());
        }
        const auto texture = imageSlot(imageIndex);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        auto& samplers = m_materials.samplers;
        const auto existing = std::ranges::find_if(
            samplers, [&](const SamplerDescription& candidate) {
                return candidate.filter == sampler->filter &&
                       candidate.addressMode == sampler->addressMode;
            }
        );
        const u64 samplerSlot = existing - samplers.begin();
        if (existing == samplers.end()) {
            samplers.push_back(*sampler);
        }
        return BaseColorSlots{*texture, samplerSlot};
    }

    Result<u64> imageSlot(u64 index) {
        auto& textures = m_materials.textures;
        const auto [it, inserted] =
            m_imageSlots.try_emplace(index, textures.size());
        if (not inserted) {
            return it->second;
        }

        // The stock shader samples base color even for factor-only materials.
        auto image =
            index == m_asset.images.size()
                ? Result<TextureUploadData>{TextureUploadData{
                      .width = 1,
                      .height = 1,
                      .pixels = {255, 255, 255, 255},
                  }}
                : decodeBaseColorImage(m_asset, index, m_files, m_imageBudget);
        if (not image) {
            return Error::unexpected(
                image.error().code(), "glTF image {}: {}", index,
                image.error().message()
            );
        }
        if (image->pixels.size() > m_imageBudget) {
            return invalidGltf("Model exceeds the decoded image byte limit");
        }
        m_imageBudget -= image->pixels.size();
        image->format = TextureFormat::rgba8unormSrgb;
        textures.push_back(std::move(*image));
        return it->second;
    }

    const fg::Asset& m_asset;
    GltfFileReader& m_files;
    GltfMaterials m_materials;
    std::unordered_map<u64, u64> m_materialSlots;
    std::unordered_map<u64, u64> m_imageSlots;
    u64 m_imageBudget{maxImageBytes};
};

Result<GltfModel> decodeModel(
    const fg::Asset& asset, GltfFileReader& files, GltfMaterialMode materialMode
) {
    auto nodes = decodeNodes(asset);
    if (not nodes) {
        return Error::unexpected(nodes.error());
    }

    std::vector<GltfMesh> meshes(asset.meshes.size());
    MaterialDecoder materials{asset, files};
    u64 geometryBudget = maxGeometryBytes;
    u64 primitiveBudget = maxPrimitives;
    for (const auto& node : *nodes) {
        if (not node.meshIndex) {
            continue;
        }
        const auto& primitives = asset.meshes[*node.meshIndex].primitives;
        if (primitives.size() > primitiveBudget) {
            return invalidGltf("glTF exceeds the instantiated primitive limit");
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
                const auto slot = materials.slotFor(primitive);
                if (not slot) {
                    return Error::unexpected(slot.error());
                }
                part.materialSlot = *slot;
            }
            mesh.primitives.push_back(std::move(part));
        }
    }

    if (primitiveBudget == maxPrimitives) {
        return invalidGltf("glTF scene contains no meshes");
    }
    return GltfModel{
        std::move(*nodes), std::move(meshes), materials.takeMaterials()
    };
}

}  // namespace

Result<GltfModel> GltfLoader::load(
    const kc::Path& path, GltfMaterialMode materialMode
) {
    GltfFileReader files{path};
    const auto bytes = files.readDocument();
    if (not bytes) {
        return Error::unexpected(bytes.error());
    }

    const bool json = files.isJson();
    if (not json) {
        if (const auto r = validateGlbLength(*bytes); not r) {
            return Error::unexpected(r.error());
        }
    }
    auto input = fg::GltfDataBuffer::FromBytes(bytes->data(), bytes->size());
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

    const auto resolved = resolveBuffers(std::move(asset.get()), files);
    if (not resolved) {
        return Error::unexpected(resolved.error());
    }
    return decodeModel(*resolved, files, materialMode);
}

}  // namespace sl
