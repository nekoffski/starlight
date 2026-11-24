#pragma once

#include <kcore/Concepts.hh>

#include "Metal.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/rhi/DeviceBuffer.hh"

namespace sl {

class MetalBuffer : public kc::NonCopyable, public kc::NonMovable {
    using Guard = FactoryGuard<MetalBuffer>;

   public:
    explicit MetalBuffer(NS::SharedPtr<MTL::Buffer> buffer, Guard);

    static Result<std::unique_ptr<MetalBuffer>> create(
        MetalContext& ctx, const DeviceBufferDescription& description
    );

    MTL::Buffer& handle() { return *m_buffer.get(); }

   private:
    NS::SharedPtr<MTL::Buffer> m_buffer;
};

}  // namespace sl
