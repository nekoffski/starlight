#pragma once

#include <memory>
#include <vector>

#include "Mesh.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/BoundingBox.hh"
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
    const BoundingBox& bounds() const { return m_bounds; }

    // Returns one composed transform per node in parent-first order.
    Result<std::vector<Mat4f>> nodeTransforms(const Mat4f& modelToWorld) const;

   private:
    Result<void> initializeBounds();

    std::vector<ModelNode> m_nodes;
    BoundingBox m_bounds;
};

}  // namespace sl
