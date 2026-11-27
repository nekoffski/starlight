#pragma once

#include <kcore/Concepts.hh>
#include <kcore/Functional.hh>
#include <span>

#include "AttachmentFormats.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

enum class LoadOp { load, clear, discard };
enum class StoreOp { store, discard };

struct ColorAttachment {
    RenderTarget target;
    LoadOp loadOp{LoadOp::load};
    StoreOp storeOp{StoreOp::store};
    Vec4f clearColor;
};

struct DepthAttachment {
    // If texture is unset, the backend supplies a depth buffer sized to the
    // window's color buffer. The pass must have exactly one color attachment
    // targeting that window.
    Opt<TextureHandle> texture;
    DepthFormat format{DepthFormat::depth32float};
    f32 clearDepth{1.0f};
    StoreOp storeOp{StoreOp::discard};
};

struct RenderPassDescription {
    Str label;
    std::span<const ColorAttachment> colorAttachments;
    Opt<DepthAttachment> depthAttachment;
};

struct IndexedDrawDescription {
    u32 indexCount{0};
    u32 firstIndex{0};
    u32 instanceCount{1};
};

class RenderPassEncoder : public kc::NonCopyable, public kc::NonMovable {
   public:
    virtual ~RenderPassEncoder() = default;

    // Returns the resolved formats for a draw pipeline on this pass.
    virtual Result<AttachmentFormats> attachmentFormats() const = 0;

    // A shader change requires a new parameter bind before drawing.
    virtual Result<void> setPipeline(GraphicsPipelineHandle pipeline) = 0;

    virtual Result<void> setVertexBuffer(const DeviceBufferSlice& slice) = 0;
    virtual Result<void> setIndexBuffer(const DeviceBufferSlice& slice) = 0;

    // Uses the active pipeline's shader layout.
    virtual Result<void> setShaderParameters(
        std::span<const ShaderParameterBlock> parameters,
        const ShaderResourceDependencies& resources
    ) = 0;

    virtual Result<void> draw(u32 vertexCount) = 0;
    virtual Result<void> drawIndexed(const IndexedDrawDescription& draw) = 0;
};

using RenderPassCallback =
    kc::MoveOnlyFunction<Result<void>(RenderPassEncoder&)>;

}  // namespace sl
