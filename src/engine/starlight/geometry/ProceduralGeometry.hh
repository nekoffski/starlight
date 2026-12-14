#pragma once

#include <kcore/Concepts.hh>

#include "GeometryData.hh"

namespace sl {

class ProceduralGeometry : public kc::StaticClass {
   public:
    // Unit cube centered at the origin, with flat normals and per-face UVs.
    // Each face occupies four vertices and six consecutive indices.
    static GeometryData cube();

    // Unit-radius sphere centered at the origin, with smooth normals and UVs.
    static GeometryData sphere();

    // Clip-space position-only triangle that covers the viewport.
    static GeometryData fullscreenTriangle();
};

}  // namespace sl
