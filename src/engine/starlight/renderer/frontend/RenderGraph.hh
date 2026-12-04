#pragma once

#include <kcore/Concepts.hh>
#include <span>
#include <variant>
#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/renderer/rhi/RenderPass.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl {

enum class UnavailableSurfacePolicy { fail, skipPass };

struct FrameDepthId {
    u64 value;
};

struct FrameDepthOutput {
    struct WholeTexture2D {};

    FrameDepthId id;
    std::variant<WholeTexture2D, CubeFace> target{WholeTexture2D{}};
    f32 clearDepth{1.0f};
    StoreOp storeOp{StoreOp::store};

    Result<void> validate(
        std::span<const DepthTextureDescription> depthTextures
    ) const;
};

struct FrameDepthTextureIndex {
    u32 textureIndex{0};
    u32 available{0};
    u32 padding[2]{};
};

static_assert(sizeof(FrameDepthTextureIndex) == 16);

struct FrameDepthRead {
    FrameDepthId id;
    Str parameterName;
    TextureShape expectedShape{TextureShape::texture2D};

    Result<void> validate(
        std::span<const DepthTextureDescription> depthTextures
    ) const;
    ShaderParameterBlock parameterBlock(
        FrameDepthTextureIndex index = {}
    ) const;
};

struct FrameColorId {
    u64 value;

    bool operator==(const FrameColorId&) const = default;
};

struct FrameColorOutput {
    FrameColorId id;
    Vec4f clearColor{0.0f};
    LoadOp loadOp{LoadOp::clear};
    StoreOp storeOp{StoreOp::store};
};

struct FrameColorRead {
    FrameColorId id;
    Str parameterName;

    ShaderParameterBlock parameterBlock(u32 textureIndex = 0) const;
};

struct FrameTextureBinding {
    TextureHandle texture;
    ShaderParameterBlock parameter;
};

struct RenderGraphPassDescription {
    Str label;
    std::vector<ColorAttachment> colorAttachments;
    Opt<DepthAttachment> depthAttachment;
    std::vector<TextureHandle> sampledDepthOutputs;
    UnavailableSurfacePolicy unavailableSurface{UnavailableSurfacePolicy::fail};
    Opt<FrameDepthOutput> frameDepthOutput;
    std::vector<FrameDepthRead> frameDepthReads;
    Opt<FrameColorOutput> frameColorOutput;
    std::vector<FrameColorRead> frameColorReads;
};

// Check the declared producer/consumer order before handles are available.
class FrameColorValidation {
   public:
    explicit FrameColorValidation(
        std::span<const ColorTextureDescription> descriptions,
        std::span<const DepthTextureDescription> depthTextures
    );

    Result<void> validatePass(const RenderGraphPassDescription& pass);

   private:
    std::span<const ColorTextureDescription> m_descriptions;
    std::span<const DepthTextureDescription> m_depthTextures;
    std::vector<Opt<StoreOp>> m_writes;
};

// Resolved texture bindings are valid for the duration of the callback.
using RenderGraphPassCallback = kc::MoveOnlyFunction<
    Result<void>(RenderPassEncoder&, std::span<const FrameTextureBinding>)>;

class RenderGraph : public kc::NonCopyable, public kc::NonMovable {
    struct Pass {
        RenderGraphPassDescription description;
        RenderGraphPassCallback record;
    };

   public:
    void addRenderPass(
        RenderGraphPassDescription description, RenderGraphPassCallback record
    );

    Result<void> record(
        RenderPassRecorder& recorder,
        std::span<const DepthTextureDescription> depthTextures = {},
        std::span<const ColorTextureDescription> colorTextures = {}
    );

   private:
    std::vector<Pass> m_passes;
};

}  // namespace sl
