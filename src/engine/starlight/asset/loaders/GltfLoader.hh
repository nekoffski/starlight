#pragma once

#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>

#include "starlight/asset/Model.hh"
#include "starlight/geometry/GeometryData.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct GltfNode {
    ModelNode node;
    Opt<u64> meshIndex;
};

struct GltfMaterial {
    Vec4f baseColor{1.0f};
    f32 metallic{1.0f};
    f32 roughness{1.0f};
    u64 textureSlot{0};
    u64 samplerSlot{0};
};

struct GltfMaterials {
    std::vector<GltfMaterial> entries;
    std::vector<TextureUploadData> textures;
    std::vector<SamplerDescription> samplers;
};

struct GltfPrimitive {
    GeometryData geometry;
    u64 materialSlot{0};
};

struct GltfMesh {
    std::vector<GltfPrimitive> primitives;
};

struct GltfModel {
    std::vector<GltfNode> nodes;
    std::vector<GltfMesh> meshes;
    GltfMaterials materials;
};

enum class GltfMaterialMode { override, authored };

class GltfLoader : public kc::StaticClass {
   public:
    static Result<GltfModel> load(
        const kc::Path& path, GltfMaterialMode materialMode
    );
};

}  // namespace sl
