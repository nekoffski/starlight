#include "Primitive.hh"

namespace sl {

Result<u32> IndexRange::indicesPerPrimitive(PrimitiveTopology topology) {
    switch (topology) {
        case PrimitiveTopology::triangles:
            return 3;
        case PrimitiveTopology::lines:
            return 2;
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Invalid primitive topology"
    );
}

Result<IndexRange> IndexRange::resolve(
    PrimitiveTopology topology, u32 indexCount, IndexRange indices
) {
    const auto primitiveIndexCount = indicesPerPrimitive(topology);
    if (not primitiveIndexCount) {
        return Error::unexpected(primitiveIndexCount.error());
    }

    const bool completePrimitives =
        indices.indexCount > 0 &&
        indices.firstIndex % *primitiveIndexCount == 0 &&
        indices.indexCount % *primitiveIndexCount == 0;
    const bool withinBuffer =
        indices.firstIndex <= indexCount &&
        indices.indexCount <= indexCount - indices.firstIndex;
    if (not completePrimitives || not withinBuffer) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid primitive index range"
        );
    }
    return indices;
}

}  // namespace sl
