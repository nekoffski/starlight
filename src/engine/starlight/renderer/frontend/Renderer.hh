#pragma once

#include <chrono>
#include <kcore/Concepts.hh>
#include <memory>
#include <queue>

#include "DrawListEncoder.hh"
#include "RenderPath.hh"
#include "RendererResourcePool.hh"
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
        return m_resourcePool.createPrimitive(description);
    }

    void destroyPrimitive(PrimitiveHandle handle);

   private:
    Result<void> validateFrame(const FramePlan& frame);
    Result<void> validatePass(
        const PassPlan& pass, u64 itemCount, Opt<DepthFormat> depthFormat
    ) const;
    /// Validates the draw's resources and geometry, then returns its shader
    /// for the parameter checks in each pass that uses the draw.
    Result<const ShaderDescription*> validateItem(
        const RenderItem& item, const ShaderResourceDependencies& frameResources
    );
    Result<void> validateSampledResourceBindings(
        const RenderItem& item, const ShaderDescription& shader
    ) const;
    Result<void> validateDrawParameters(
        const ShaderDescription& shader, const RenderItem& item,
        const PassPlan& pass
    ) const;
    Result<void> validatePrimitive(
        const ShaderDescription& shader, const PrimitiveDraw& draw
    );

    Config m_config;
    RenderDevice& m_device;

    RendererResourcePool m_resourcePool;
    DrawListEncoder m_drawListEncoder;

    std::queue<FramePlan> m_pendingFrames;
};

}  // namespace sl
