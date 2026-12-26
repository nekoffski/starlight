#pragma once

#include <kcore/IdAllocator.hh>
#include <unordered_map>

#include "starlight/core/Core.hh"
#include "starlight/geometry/GeometryData.hh"
#include "starlight/renderer/core/Primitive.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/rhi/RenderDevice.hh"

namespace sl {

struct Primitive {
    VertexLayout vertexLayout;
    DeviceBufferHandle vertexBuffer;
    DeviceBufferHandle indexBuffer;
    u32 vertexBufferOffset;
    u32 indexBufferOffset;
    u32 indexCount;
    PrimitiveTopology topology{PrimitiveTopology::triangles};

    Result<IndexRange> resolveIndexRange() const {
        return resolveIndexRange(IndexRange{0, indexCount});
    }
    Result<IndexRange> resolveIndexRange(IndexRange range) const;
};

class PrimitivePool : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit PrimitivePool(RenderDevice& device);

    Result<PrimitiveHandle> createPrimitive(const GeometryData& description);
    void destroyPrimitive(PrimitiveHandle handle);
    /// Borrows the record until the primitive is destroyed. A stale handle
    /// returns null.
    const Primitive* getPrimitive(PrimitiveHandle handle) const;

   private:
    RenderDevice& m_device;
    kc::TypeIdAllocator m_idAllocator;

    std::unordered_map<PrimitiveHandle, Primitive> m_primitives;
};

}  // namespace sl
