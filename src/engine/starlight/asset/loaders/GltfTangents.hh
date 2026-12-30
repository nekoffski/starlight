#pragma once

#include <kcore/Concepts.hh>
#include <span>

#include "starlight/geometry/GeometryData.hh"
#include "starlight/geometry/Vertex.hh"

namespace sl {

class GltfTangents : public kc::StaticClass {
   public:
    // The loader has validated the triangle indices and vertex attributes.
    static Result<GeometryData> generate(
        std::span<const Vertex3> vertices, std::span<const u32> indices,
        u64 byteBudget
    );
};

}  // namespace sl
