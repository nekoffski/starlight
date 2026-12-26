#pragma once

#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

enum class PrimitiveTopology { triangles, lines };

struct IndexRange {
    u32 firstIndex{0};
    u32 indexCount{0};

    static Result<u32> indicesPerPrimitive(PrimitiveTopology topology);
    static Result<IndexRange> resolve(
        PrimitiveTopology topology, u32 totalIndices, IndexRange range
    );

    bool operator==(const IndexRange&) const = default;
};

// Non-owning draw selection; no range means the whole uploaded primitive.
struct PrimitiveDraw {
    PrimitiveHandle primitive;
    Opt<IndexRange> indexRange;

    bool operator==(const PrimitiveDraw&) const = default;
};

}  // namespace sl
