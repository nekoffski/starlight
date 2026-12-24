#pragma once

#include <kcore/Concepts.hh>

#include "GeometryData.hh"
#include "PrimitiveShape.hh"
#include "starlight/core/Error.hh"

namespace sl {

class ProceduralGeometry : public kc::StaticClass {
   public:
    static bool supportsPrimitive(PrimitiveShape shape);
    static Result<GeometryData> primitive(PrimitiveShape shape);

    // Unit cube centered at the origin, with flat normals and per-face UVs.
    // Each face occupies four vertices and six consecutive indices.
    static GeometryData cube();

    // Unit cube centered at the origin with one line per edge.
    static GeometryData wireCube();

    // Unit-radius sphere centered at the origin, with smooth normals and UVs.
    static GeometryData sphere();

    // Clip-space position-only triangle that covers the viewport.
    static GeometryData fullscreenTriangle();

   private:
    using PrimitiveGenerator = GeometryData (*)();
    static PrimitiveGenerator generatorFor(PrimitiveShape shape);
};

}  // namespace sl
