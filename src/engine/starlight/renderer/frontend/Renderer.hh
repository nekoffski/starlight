#pragma once

#include <kcore/Concepts.hh>
#include <memory>
#include <queue>
#include <span>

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

class Renderer : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit Renderer(const Config& config, RenderDevice& device);

    bool tick();
    void flush();

    Result<void> submit(const RenderRequest& request);
    Result<void> submit(const RenderRequest& request, const RenderPath& path);

    Result<SurfaceHandle> createTarget(
        std::shared_ptr<RenderSurfaceProvider> surfaceProvider
    );
    void destroyTarget(SurfaceHandle target);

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
    Result<void> validateFrame(const PreparedFrame& frame);
    Result<void> validatePass(
        const PreparedPass& pass, const PreparedFrame& frame
    ) const;
    Result<void> validateItem(const PreparedFrame& frame, u64 itemIndex);
    Result<void> validateTextureRequirements(
        const RenderItem& item, const ShaderDescription& shader
    ) const;
    Result<void> validateItemParameters(
        const ShaderDescription& shader, const RenderItem& item,
        std::span<const PreparedPass> passes, u64 itemIndex
    ) const;
    Result<void> validatePrimitive(
        const ShaderDescription& shader, const PrimitiveDraw& draw
    );

    void tryToSubmitFrame();

    Config m_config;
    RenderDevice& m_device;

    RendererResourcePool m_resourcePool;
    DrawListEncoder m_drawListEncoder;

    std::queue<PreparedFrame> m_pendingFrames;
};

}  // namespace sl
