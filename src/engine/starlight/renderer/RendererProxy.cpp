#include "RendererProxy.hh"

#include "frontend/ForwardRenderPath.hh"

namespace sl {
namespace {

template <typename T>
Result<T> waitForReply(Result<std::future<Result<T>>> completion) {
    if (not completion) {
        return Error::unexpected(completion.error());
    }
    try {
        return completion->get();
    } catch (const std::future_error& e) {
        return Error::unexpected(
            ErrorCode::invalidFuture, "Renderer reply failed: {}", e.what()
        );
    }
}

Result<void> waitForReply(Result<std::future<void>> completion) {
    if (not completion) {
        return Error::unexpected(completion.error());
    }
    try {
        completion->get();
        return {};
    } catch (const std::future_error& e) {
        return Error::unexpected(
            ErrorCode::invalidFuture, "Renderer reply failed: {}", e.what()
        );
    }
}

}  // namespace

RendererProxy::RendererProxy(RendererCommandSubmitter submitter)
    : m_submitter(std::move(submitter)) {}

Result<PrimitiveHandle> RendererProxy::createPrimitive(
    const GeometryData& description
) {
    return waitForReply(createPrimitiveAsync(description));
}

Result<std::future<Result<PrimitiveHandle>>>
RendererProxy::createPrimitiveAsync(const GeometryData& description) {
    return enqueueWithReply(
        RendererCreatePrimitive{description},
        "Could not submit renderer upload primitive command"
    );
}

Result<void> RendererProxy::requestPrimitiveRelease(PrimitiveHandle primitive) {
    return enqueue(
        RendererDestroyPrimitive{primitive},
        "Renderer primitive release command rejected"
    );
}

Result<ShaderHandle> RendererProxy::createShader(
    const ShaderDescription& description
) {
    return waitForReply(createShaderAsync(description));
}

Result<std::future<Result<ShaderHandle>>> RendererProxy::createShaderAsync(
    const ShaderDescription& description
) {
    return enqueueWithReply(
        RendererCreateShader{description},
        "Could not submit renderer create shader command"
    );
}

Result<void> RendererProxy::requestShaderRelease(ShaderHandle handle) {
    return enqueue(
        RendererDestroyShader{handle},
        "Renderer shader release command rejected"
    );
}

Result<void> RendererProxy::flushPendingFrames() {
    return waitForReply(enqueueWithReply(
        RendererFlushPendingFrames{},
        "Renderer flush pending frames command rejected"
    ));
}

Result<SurfaceHandle> RendererProxy::attachSurface(
    std::shared_ptr<RenderSurfaceProvider> provider
) {
    return waitForReply(enqueueWithReply(
        RendererAttachSurface{std::move(provider)},
        "Renderer attach surface command rejected"
    ));
}

Result<void> RendererProxy::detachSurface(SurfaceHandle surface) {
    return waitForReply(enqueueWithReply(
        RendererDetachSurface{.surface = surface},
        "Renderer detach surface command rejected"
    ));
}

Result<void> RendererProxy::submit(const RenderRequest& request) {
    static const auto path = std::make_shared<const ForwardRenderPath>();
    return submit(request, path);
}

Result<void> RendererProxy::submit(
    const RenderRequest& request, std::shared_ptr<const RenderPath> path
) {
    return waitForReply(enqueueWithReply(
        RendererSubmit{.request = request, .path = std::move(path)},
        "Could not submit renderer submit command"
    ));
}

Result<TextureHandle> RendererProxy::createTexture(
    const TextureUploadData& description
) {
    return waitForReply(createTextureAsync(description));
}

Result<std::future<Result<TextureHandle>>> RendererProxy::createTextureAsync(
    const TextureUploadData& description
) {
    return enqueueWithReply(
        RendererCreateTexture{description},
        "Renderer create texture command rejected"
    );
}

Result<void> RendererProxy::requestTextureRelease(TextureHandle handle) {
    return enqueue(
        RendererDestroyTexture{handle},
        "Renderer texture release command rejected"
    );
}

Result<SamplerHandle> RendererProxy::createSampler(
    const SamplerDescription& description
) {
    return waitForReply(createSamplerAsync(description));
}

Result<std::future<Result<SamplerHandle>>> RendererProxy::createSamplerAsync(
    const SamplerDescription& description
) {
    return enqueueWithReply(
        RendererCreateSampler{description},
        "Renderer create sampler command rejected"
    );
}

Result<void> RendererProxy::requestSamplerRelease(SamplerHandle handle) {
    return enqueue(
        RendererDestroySampler{handle},
        "Renderer sampler release command rejected"
    );
}

Result<void> RendererProxy::enqueue(
    RendererCommand command, const char* rejectionMessage
) {
    if (not m_submitter.submit(std::move(command))) {
        return Error::unexpected(
            ErrorCode::rendererCommandRejected, rejectionMessage
        );
    }
    return {};
}

}  // namespace sl
