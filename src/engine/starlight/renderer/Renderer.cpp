#include "Renderer.hh"

#include <kcore/Functional.hh>
#include <thread>

#include "frame/ForwardRenderPath.hh"

namespace sl {

Renderer::Renderer(const Config& config, RenderDevice& device)
    : m_device(device),
      m_primitivePool(device),
      m_frameValidator(device, m_primitivePool, config.renderer.maxTextures),
      m_drawListEncoder(device, m_primitivePool),
      m_maxPendingFrames(config.renderer.maxFramesInFlight),
      m_lightLimits(config.renderer) {}

FrameProgress Renderer::processPendingFrame() {
    if (not hasPendingFrames()) {
        return FrameProgress::noPendingFrame;
    }

    const auto& frame = m_pendingFrames.front();
    KCORE_NAMED_DEFER(frameDropper) { m_pendingFrames.pop(); };

    const auto r = m_device.trySubmitFrame([this, &frame](auto& recorder) {
        return m_drawListEncoder.encode(recorder, frame);
    });

    if (not r) [[unlikely]] {
        if (r.error().code() == ErrorCode::tooManyFramesInFlight) {
            frameDropper.dismiss();
            return FrameProgress::slotBusy;
        }
        log::error("Failed to record frame: {}", r.error());
    }
    return FrameProgress::consumed;
}

void Renderer::flushPendingFrames() {
    while (hasPendingFrames()) {
        if (processPendingFrame() == FrameProgress::slotBusy) {
            std::this_thread::sleep_for(frameSlotRetryDelay);
        }
    }
}

Result<void> Renderer::submit(RenderRequest request) {
    return submit(std::move(request), ForwardRenderPath{});
}

Result<void> Renderer::submit(RenderRequest request, const RenderPath& path) {
    if (m_pendingFrames.size() >= m_maxPendingFrames) {
        return Error::unexpected(
            ErrorCode::tooManyFrameRequests, "Too many frame requests"
        );
    }

    auto frame = path.prepare(
        std::move(request),
        {.lookupShader = [this](
                             ShaderHandle shader
                         ) { return m_device.getShaderDescription(shader); },
         .limits = m_lightLimits}
    );
    if (not frame) {
        return Error::unexpected(frame.error());
    }
    if (const auto r = m_frameValidator.validate(*frame); not r) {
        return r;
    }

    m_pendingFrames.push(std::move(*frame));
    return {};
}

Result<ShaderHandle> Renderer::createShader(
    const ShaderDescription& description
) {
    const auto r = description.validateParameterNames();
    if (not r) {
        return Error::unexpected(r.error());
    }
    return m_device.createShader(description);
}

Result<SurfaceHandle> Renderer::attachSurface(
    std::shared_ptr<RenderSurfaceProvider> surfaceProvider
) {
    auto surface = m_device.attachSurface(std::move(surfaceProvider));

    if (not surface) {
        return Error::unexpected(
            ErrorCode::surfaceCreationFailed,
            "Failed to attach render surface: {}", surface.error()
        );
    }
    return *surface;
}

void Renderer::detachSurface(SurfaceHandle surface) {
    if (not m_device.hasSurface(surface)) {
        return;
    }
    waitForFrames();
    m_device.destroySurface(surface);
}

// shortcut: GPU-idle release stalls; defer retirement when resources churn.
void Renderer::waitForFrames() {
    flushPendingFrames();
    m_device.waitIdle();
}

void Renderer::destroyTexture(TextureHandle handle) {
    waitForFrames();
    m_device.destroyTexture(handle);
}

void Renderer::destroySampler(SamplerHandle handle) {
    waitForFrames();
    m_device.destroySampler(handle);
}

void Renderer::destroyPrimitive(PrimitiveHandle handle) {
    if (not m_primitivePool.getPrimitive(handle)) {
        return;
    }
    waitForFrames();
    m_primitivePool.destroyPrimitive(handle);
}

void Renderer::destroyShader(ShaderHandle handle) {
    waitForFrames();
    m_drawListEncoder.destroyPipelinesForShader(handle);
    m_device.destroyShader(handle);
}

}  // namespace sl
