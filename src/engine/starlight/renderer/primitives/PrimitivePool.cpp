#include "PrimitivePool.hh"

#include <cstring>
#include <kcore/Functional.hh>
#include <kcore/Pipeline.hh>

namespace sl {
namespace {

Result<u32> indicesPerPrimitive(PrimitiveTopology topology) {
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

Result<void> validatePrimitiveLayout(const GeometryData& data) {
    const auto primitiveIndexCount = indicesPerPrimitive(data.topology);
    if (not primitiveIndexCount) {
        return Error::unexpected(primitiveIndexCount.error());
    }

    const bool validCounts = data.vertexCount > 0 && data.indexCount > 0 &&
                             data.indexCount % *primitiveIndexCount == 0;
    if (not validCounts) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Geometry requires a vertex layout, vertices, and complete "
            "primitive indices"
        );
    }
    return validateVertexLayout(data.vertexLayout);
}

Result<void> validatePrimitiveByteCounts(const GeometryData& data) {
    const auto stride = data.vertexLayout.stride;
    const bool validVertexBytes =
        data.vertexData.size() % data.vertexCount == 0 &&
        data.vertexData.size() / data.vertexCount == stride;
    const bool packedIndices =
        data.indexData.size() == u64(data.indexCount) * sizeof(u32);
    if (not validVertexBytes || not packedIndices) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Geometry byte counts do not match its layout and counts"
        );
    }
    return {};
}

Result<void> validatePrimitiveIndices(const GeometryData& data) {
    for (u32 i = 0; i < data.indexCount; ++i) {
        u32 index;
        std::memcpy(
            &index, data.indexData.data() + size_t(i) * sizeof(index),
            sizeof(index)
        );
        if (index >= data.vertexCount) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Geometry index exceeds vertex count"
            );
        }
    }
    return {};
}

Result<void> validatePrimitiveUpload(const GeometryData& data) {
    return kc::startPipeline([&] { return validatePrimitiveLayout(data); })
        .then([&] { return validatePrimitiveByteCounts(data); })
        .then([&] { return validatePrimitiveIndices(data); })
        .result();
}

}  // namespace

Result<IndexRange> Primitive::resolveIndexRange(
    const Opt<IndexRange>& range
) const {
    const auto indices = range.value_or(IndexRange{0, indexCount});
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

PrimitivePool::PrimitivePool(RenderDevice& device) : m_device(device) {}

Result<PrimitiveHandle> PrimitivePool::createPrimitive(
    const GeometryData& description
) {
    const auto r = validatePrimitiveUpload(description);
    if (not r) {
        return Error::unexpected(r.error());
    }
    DeviceBufferDescription vertexBufferDescription{
        .usage = DeviceBufferUsage::vertexBuffer,
        .bytes = description.vertexData
    };

    auto vertexBuffer = m_device.createBuffer(vertexBufferDescription);

    if (not vertexBuffer) {
        return Error::unexpected(vertexBuffer.error());
    }
    kc::DeferCall releaseVertex{[&] { m_device.destroyBuffer(*vertexBuffer); }};

    DeviceBufferDescription indexBufferDescription{
        .usage = DeviceBufferUsage::indexBuffer,
        .bytes = description.indexData,
    };

    auto indexBuffer = m_device.createBuffer(indexBufferDescription);

    if (not indexBuffer) {
        return Error::unexpected(indexBuffer.error());
    }
    kc::DeferCall releaseIndex{[&] { m_device.destroyBuffer(*indexBuffer); }};

    PrimitiveHandle handle{m_idAllocator.acquire<Primitive>()};

    Primitive primitive{
        .vertexLayout = description.vertexLayout,
        .vertexBuffer = *vertexBuffer,
        .indexBuffer = *indexBuffer,
        .vertexBufferOffset = 0,
        .indexBufferOffset = 0,
        .indexCount = description.indexCount,
        .topology = description.topology
    };
    m_primitives.emplace(handle, std::move(primitive));
    releaseIndex.dismiss();
    releaseVertex.dismiss();

    return handle;
}

void PrimitivePool::destroyPrimitive(PrimitiveHandle handle) {
    if (const auto found = m_primitives.find(handle);
        found != m_primitives.end()) {
        m_device.destroyBuffer(found->second.vertexBuffer);
        m_device.destroyBuffer(found->second.indexBuffer);
        m_primitives.erase(found);
    }
}

const Primitive* PrimitivePool::getPrimitive(PrimitiveHandle handle) const {
    if (auto it = m_primitives.find(handle); it != m_primitives.end()) {
        return &it->second;
    }
    return nullptr;
}

}  // namespace sl
