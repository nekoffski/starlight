#pragma once

#include <kcore/Concepts.hh>

#include "GeometryData.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/BoundingBox.hh"

namespace sl {

class GeometryBounds : public kc::StaticClass {
   public:
    // Enclose indexed float positions at location zero, with 2D positions in
    // XY.
    static Result<BoundingBox> calculate(const GeometryData& data);
};

}  // namespace sl
