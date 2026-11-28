#include "MetalDevice.hh"

namespace sl {

MetalDevice::MetalDevice(const Config& config, Guard guard)
    : m_config(config), m_resourcePool(config, m_ctx) {
    log::trace("MetalDevice created");

    for (u64 i = 0u; i < m_config.renderer.maxFramesInFlight; ++i) {
        m_frames.push_back(std::make_unique<FrameSlot>(m_resourcePool));
    }
}

MetalDevice::~MetalDevice() {
    waitIdle();
    log::trace("MetalDevice destroyed");
}

std::unique_ptr<MetalDevice> MetalDevice::create(const Config& config) {
    return std::make_unique<MetalDevice>(config, Guard{});
}

const ShaderDescription* MetalDevice::getShaderDescription(
    ShaderHandle handle
) const {
    const auto* shader = m_resourcePool.getShader(handle);
    return shader ? &shader->description() : nullptr;
}

void MetalDevice::waitIdle() {
    for (const auto& frame : m_frames) {
        frame->latch->wait();
    }
}

Result<void> MetalDevice::trySubmitFrame(RecordFrame record) {
    auto& slot = *m_frames[m_nextFrameSlot];

    if (not slot.latch->tryAcquire()) {
        return Error::unexpected(
            ErrorCode::tooManyFramesInFlight, "Frame context is busy"
        );
    }

    auto* autoreleasePool = NS::AutoreleasePool::alloc()->init();

    KCORE_NAMED_DEFER(latchReleaser) { slot.latch->release(); };
    KCORE_NAMED_DEFER(poolReleaser) { autoreleasePool->release(); };
    KCORE_NAMED_DEFER(unsubmittedDepth) { slot.depthTextures.clear(); };

    auto* commandBuffer = m_ctx.commandQueue().commandBuffer();

    if (not commandBuffer) {
        return Error::unexpected(
            ErrorCode::renderEncodingFailed, "Failed to create command buffer"
        );
    }

    MetalRenderPassRecorder recorder{
        m_resourcePool, commandBuffer, slot.depthTextures
    };

    if (const auto r = record(recorder); not r) {
        return r;
    }
    slot.depthTextures.finishRecording();

    // A waiter can finish while the completion handler is still notifying.
    commandBuffer->addCompletedHandler(
        [latch = slot.latch](MTL::CommandBuffer*) { latch->release(); }
    );
    recorder.schedulePresentations();
    commandBuffer->commit();

    unsubmittedDepth.dismiss();
    latchReleaser.dismiss();
    m_nextFrameSlot =
        (m_nextFrameSlot + 1) % m_config.renderer.maxFramesInFlight;

    return {};
}

}  // namespace sl
