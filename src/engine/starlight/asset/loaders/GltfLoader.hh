#pragma once

#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>

#include "starlight/asset/Model.hh"
#include "starlight/geometry/GeometryData.hh"

namespace sl {

struct GltfNode {
    ModelNode node;
    Opt<u64> meshIndex;
};

struct GltfMesh {
    std::vector<GeometryData> primitives;
};

struct GltfModel {
    std::vector<GltfNode> nodes;
    std::vector<GltfMesh> meshes;
};

class GltfLoader : public kc::StaticClass {
   public:
    static Result<GltfModel> load(const kc::Path& path);
};

}  // namespace sl
