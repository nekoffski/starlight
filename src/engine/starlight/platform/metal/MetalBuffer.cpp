#include "MetalBuffer.hh"

namespace sl {

MetalBuffer::MetalBuffer(NS::SharedPtr<MTL::Buffer> buffer, Guard)
    : m_buffer(std::move(buffer)) {}

Result<std::unique_ptr<MetalBuffer>> MetalBuffer::create(
    MetalContext& ctx, const DeviceBufferDescription& description
) {
    if (description.bytes.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Buffer description is empty"
        );
    }

    if (description.bytes.size() > ctx.device().maxBufferLength()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Buffer description exceeds maximum length"
        );
    }

    auto buffer = NS::TransferPtr(ctx.device().newBuffer(
        description.bytes.data(),
        static_cast<NS::Integer>(description.bytes.size()),
        MTL::ResourceStorageModeShared
    ));

    if (not buffer) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create Metal buffer"
        );
    }

    return std::make_unique<MetalBuffer>(std::move(buffer), Guard{});
}

}  // namespace sl
