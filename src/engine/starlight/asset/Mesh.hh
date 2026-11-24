#pragma once

#include "Geometry.hh"
#include "Material.hh"
#include "starlight/core/Core.hh"
#include "starlight/renderer/core/Primitive.hh"

namespace sl {

struct MeshPart {
    GeometryRef geometry;
    Opt<IndexRange> indexRange;
    MaterialRef material;
};

class Mesh;
using MeshRef = std::shared_ptr<const Mesh>;

// Shared geometry sections and their default materials; no instance transform.
class Mesh {
    using Guard = FactoryGuard<Mesh>;

   public:
    // Requires published geometry and a material for every part.
    // Index ranges are validated by renderer submission.
    static Result<MeshRef> create(std::vector<MeshPart> parts);

    explicit Mesh(std::vector<MeshPart> parts, Guard);

    const std::vector<MeshPart>& parts() const { return m_parts; }

   private:
    std::vector<MeshPart> m_parts;
};

}  // namespace sl
