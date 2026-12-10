#pragma once

#include <future>
#include <memory>
#include <variant>

#include "starlight/core/Error.hh"
#include "starlight/geometry/GeometryData.hh"
#include "starlight/renderer/core/Primitive.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/frontend/RenderPath.hh"
#include "starlight/renderer/rhi/RenderSurfaceProvider.hh"

namespace sl {

struct RendererNoop {};

struct RendererFlushPendingFrames {
    std::promise<void> completion;
};

struct RendererAttachSurface {
    std::shared_ptr<RenderSurfaceProvider> surfaceProvider;
    std::promise<Result<SurfaceHandle>> completion;
};

struct RendererDetachSurface {
    SurfaceHandle surface;
    std::promise<void> completion;
};

struct RendererSubmit {
    std::promise<Result<void>> completion;
    RenderRequest request;
    std::shared_ptr<const RenderPath> path;
};

struct RendererCreateShader {
    ShaderDescription description;
    std::promise<Result<ShaderHandle>> completion;
};

struct RendererDestroyShader {
    ShaderHandle handle;
};

struct RendererCreatePrimitive {
    GeometryData description;
    std::promise<Result<PrimitiveHandle>> completion;
};

struct RendererDestroyPrimitive {
    PrimitiveHandle primitive;
};

struct RendererCreateTexture {
    TextureUploadData description;
    std::promise<Result<TextureHandle>> completion;
};

struct RendererDestroyTexture {
    TextureHandle handle;
};

struct RendererCreateSampler {
    SamplerDescription description;
    std::promise<Result<SamplerHandle>> completion;
};

struct RendererDestroySampler {
    SamplerHandle handle;
};

using RendererCommand = std::variant<
    RendererNoop, RendererFlushPendingFrames, RendererAttachSurface,
    RendererDetachSurface, RendererSubmit, RendererCreateShader,
    RendererDestroyShader, RendererCreatePrimitive, RendererDestroyPrimitive,
    RendererCreateTexture, RendererDestroyTexture, RendererCreateSampler,
    RendererDestroySampler>;

}  // namespace sl
