#pragma once

#include <chrono>
#include <kcore/Concepts.hh>
#include <memory>
#include <queue>

#include "frame/DrawListEncoder.hh"
#include "frame/FramePlanValidator.hh"
#include "frame/RenderPath.hh"
#include "primitives/PrimitivePool.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Core.hh"
#include "starlight/renderer/core/Primitive.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/rhi/RenderDevice.hh"
#include "starlight/renderer/rhi/RenderSurfaceProvider.hh"

namespace sl {

enum class FrameProgress {
    noPendingFrame,
    consumed,  // The plan was recorded or dropped.
    slotBusy,
};

class Renderer : public kc::NonCopyable, public kc::NonMovable {
   public:
    static constexpr auto frameSlotRetryDelay = std::chrono::milliseconds{1};

    explicit Renderer(const Config& config, RenderDevice& device);

    bool hasPendingFrames() const { return not m_pendingFrames.empty(); }
    FrameProgress processPendingFrame();
    void flushPendingFrames();

    Result<void> submit(RenderRequest request);
    Result<void> submit(RenderRequest request, const RenderPath& path);

    Result<SurfaceHandle> attachSurface(
        std::shared_ptr<RenderSurfaceProvider> surfaceProvider
    );
    void detachSurface(SurfaceHandle surface);

    Result<TextureHandle> createTexture(const TextureUploadData& data) {
        return m_device.createTexture(data);
    }
    Result<SamplerHandle> createSampler(const SamplerDescription& description) {
        return m_device.createSampler(description);
    }
    void destroyTexture(TextureHandle handle);
    void destroySampler(SamplerHandle handle);

    Result<ShaderHandle> createShader(const ShaderDescription& description);

    void destroyShader(ShaderHandle handle);

    Result<PrimitiveHandle> createPrimitive(const GeometryData& description) {
        return m_primitivePool.createPrimitive(description);
    }

    void destroyPrimitive(PrimitiveHandle handle);

   private:
    void waitForFrames();

    RenderDevice& m_device;
    PrimitivePool m_primitivePool;
    FramePlanValidator m_frameValidator;
    DrawListEncoder m_drawListEncoder;

    const u16 m_maxPendingFrames;
    const ForwardLightLimits m_lightLimits;
    std::queue<FramePlan> m_pendingFrames;
};

}  // namespace sl
