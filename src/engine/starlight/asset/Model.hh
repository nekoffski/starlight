#pragma once

#include "Mesh.hh"
#include "starlight/core/Core.hh"
#include "starlight/math/Math.hh"

namespace sl {

struct ModelNode {
    Str name;
    // No parent means a root. Parents must precede their children in the array.
    Opt<u32> parent;
    Mat4f localToParent{1.0f};
    // Empty for grouping nodes; multiple nodes may share a mesh.
    MeshRef mesh;
};

class Model;
using ModelRef = std::shared_ptr<const Model>;

class Model {
    using Guard = FactoryGuard<Model>;

   public:
    static Result<ModelRef> create(std::vector<ModelNode> nodes);

    static Result<ModelRef> fromGeometry(
        const GeometryRef& geometry, const MaterialRef& material, Str name = {}
    );

    explicit Model(std::vector<ModelNode> nodes, Guard);

    const std::vector<ModelNode>& nodes() const { return m_nodes; }

   private:
    std::vector<ModelNode> m_nodes;
};

}  // namespace sl
