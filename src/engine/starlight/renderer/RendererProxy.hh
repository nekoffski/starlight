#pragma once

#include "core/Shader.hh"
#include "executor/RendererCommandSubmitter.hh"
#include "frontend/RenderRequest.hh"
#include "rhi/RenderSurfaceProvider.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/geometry/GeometryData.hh"

namespace sl {

/// Sends commands to the render worker. Resource release requests acknowledge
/// queueing. Frame submission acknowledges acceptance of the prepared frame.
class RendererProxy {
   public:
    explicit RendererProxy(RendererCommandSubmitter submitter);

    Result<PrimitiveHandle> createPrimitive(const GeometryData& description);
    Result<std::future<Result<PrimitiveHandle>>> createPrimitiveAsync(
        const GeometryData& description
    );
    Result<void> requestPrimitiveRelease(PrimitiveHandle primitive);

    Result<TextureHandle> createTexture(const TextureUploadData& description);
    Result<std::future<Result<TextureHandle>>> createTextureAsync(
        const TextureUploadData& description
    );
    Result<void> requestTextureRelease(TextureHandle handle);

    Result<SamplerHandle> createSampler(const SamplerDescription& description);
    Result<std::future<Result<SamplerHandle>>> createSamplerAsync(
        const SamplerDescription& description
    );
    Result<void> requestSamplerRelease(SamplerHandle handle);

    /// Waits for earlier commands and drains the renderer's pending CPU frames.
    Result<void> flushPendingFrames();

    Result<SurfaceHandle> attachSurface(
        std::shared_ptr<RenderSurfaceProvider> provider
    );
    /// Waits for detachment. Keep the provider alive on its owning thread
    /// until this call succeeds.
    Result<void> detachSurface(SurfaceHandle surface);

    Result<std::future<Result<ShaderHandle>>> createShaderAsync(
        const ShaderDescription& description
    );
    Result<ShaderHandle> createShader(const ShaderDescription& description);

    Result<void> requestShaderRelease(ShaderHandle handle);

    Result<void> submit(const RenderRequest& request);
    Result<void> submit(
        const RenderRequest& request, std::shared_ptr<const RenderPath> path
    );

   private:
    Result<void> enqueue(RendererCommand command, const char* rejectionMessage);

    template <typename Command>
    auto enqueueWithReply(Command command, const char* rejectionMessage)
        -> Result<decltype(command.completion.get_future())> {
        auto completion = command.completion.get_future();
        const auto r = enqueue(std::move(command), rejectionMessage);
        if (not r) {
            return Error::unexpected(r.error());
        }
        return completion;
    }

    RendererCommandSubmitter m_submitter;
};

}  // namespace sl
