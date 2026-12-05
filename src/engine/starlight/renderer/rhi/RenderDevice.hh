#pragma once

#include <kcore/Concepts.hh>
#include <kcore/Functional.hh>

#include "DeviceBuffer.hh"
#include "GraphicsPipeline.hh"
#include "RenderPassRecorder.hh"
#include "RenderSurfaceProvider.hh"
#include "starlight/core/Core.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/Shader.hh"

namespace sl {

class RenderDevice : public kc::NonCopyable, public kc::NonMovable {
   public:
    using RecordFrame = kc::MoveOnlyFunction<Result<void>(RenderPassRecorder&)>;

    virtual ~RenderDevice() = default;

    virtual Result<SurfaceHandle> attachSurface(
        std::shared_ptr<RenderSurfaceProvider> provider
    ) = 0;
    virtual bool hasSurface(SurfaceHandle handle) const = 0;
    virtual void destroySurface(SurfaceHandle handle) = 0;

    virtual Result<ShaderHandle> createShader(
        const ShaderDescription& description
    ) = 0;
    virtual void destroyShader(ShaderHandle handle) = 0;
    virtual const ShaderDescription* getShaderDescription(
        ShaderHandle handle
    ) const = 0;

    virtual Result<GraphicsPipelineHandle> createGraphicsPipeline(
        const GraphicsPipelineDescription& description
    ) = 0;
    virtual void destroyGraphicsPipeline(GraphicsPipelineHandle handle) = 0;

    virtual Result<DeviceBufferHandle> createBuffer(
        const DeviceBufferDescription& description
    ) = 0;
    virtual void destroyBuffer(DeviceBufferHandle handle) = 0;

    // Invoke callback synchronously at most once. A busy slot returns
    // tooManyFramesInFlight before invoking it. Discard failed recordings.
    virtual Result<void> trySubmitFrame(RecordFrame callback) = 0;

    virtual Result<TextureHandle> createTexture(
        const TextureUploadData& data
    ) = 0;
    virtual Result<TextureHandle> createDepthTexture(
        const DepthTextureDescription& description
    ) = 0;
    virtual void destroyTexture(TextureHandle handle) = 0;
    virtual Result<ShaderResourceKind> sampledTextureKind(
        TextureHandle handle
    ) const = 0;
    virtual Result<SamplerHandle> createSampler(
        const SamplerDescription& description
    ) = 0;
    virtual void destroySampler(SamplerHandle handle) = 0;
    virtual Result<void> validateResources(
        const ShaderResourceDependencies& resources
    ) const = 0;

    virtual void waitIdle() = 0;
};

}  // namespace sl
