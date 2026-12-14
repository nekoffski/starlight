#pragma once

#include <span>
#include <variant>
#include <vector>

#include "FrameTextureBinding.hh"
#include "starlight/renderer/rhi/RenderPass.hh"

namespace sl {

enum class UnavailableSurfacePolicy { fail, skipPass };

/// Index into `FramePlan::depthTextures`.
struct FrameDepthId {
    u64 value;

    bool operator==(const FrameDepthId&) const = default;
};

/// Addresses one writable part of a frame depth texture. A 2D texture uses
/// index zero and a cube uses the face index.
struct FrameDepthSubresource {
    FrameDepthId id;
    u32 index;
};

/// Selects the depth buffer paired with the pass's window color attachment.
struct WindowDepth {};

struct Depth2D {
    explicit constexpr Depth2D(FrameDepthId id) : id(id) {}

    FrameDepthId id;
};

/// Point-shadow passes share the cube ID and write one distinct face each.
struct CubeFaceDepth {
    explicit constexpr CubeFaceDepth(FrameDepthId id, CubeFace face)
        : id(id), face(face) {}

    FrameDepthId id;
    CubeFace face;
};

/// Declares depth before recording resolves the target to a backend attachment.
struct PassDepth {
    std::variant<Depth2D, CubeFaceDepth, WindowDepth> target;
    f32 clearDepth{1.0f};
    StoreOp storeOp{StoreOp::store};

    /// Window depth yields `nullopt` because the color attachment selects
    /// its window.
    Opt<FrameDepthSubresource> frameSubresource() const;

    /// Validates a frame-texture write before looking up its declared format.
    /// Window depth uses the fixed surface depth format.
    Result<DepthFormat> checkedFormat(
        std::span<const DepthTextureDescription> depthTextures
    ) const;
};

/// Declares a texture dependency on an earlier depth writer and names the
/// shader parameter that receives the resolved texture index. The shape must
/// match the declaration so the shader can sample the correct texture kind.
struct FrameDepthRead {
    FrameDepthId id;
    Str parameterName;
    TextureShape expectedShape{TextureShape::texture2D};
    // Both destinations require a stored texture.
    DepthDestination destination{ScalarDepth{}};

    /// Checks the ID and expected shape against the declared textures.
    Result<void> validate(
        std::span<const DepthTextureDescription> depthTextures
    ) const;
};

/// Index into `FramePlan::colorTextures`.
struct FrameColorId {
    u64 value;

    bool operator==(const FrameColorId&) const = default;
};

/// Selects a window or a texture declared in the frame plan for one color slot.
/// A frame texture requires `LoadOp::clear` and occupies the pass's sole
/// color slot.
struct ColorAttachmentPlan {
    std::variant<SurfaceHandle, FrameColorId> target;
    LoadOp loadOp{LoadOp::load};
    StoreOp storeOp{StoreOp::store};
    Vec4f clearColor{0.0f};
};

/// Names a frame color texture to sample and the shader parameter that will
/// receive its table index. The plan must declare an earlier storing writer.
struct FrameColorRead {
    FrameColorId id;
    Str parameterName;
};

/// The recorder resolves the plan's texture IDs before encoding draws.
/// A pass can sample declared depth textures with an empty depth attachment.
struct FramePassDescription {
    Str label;
    std::vector<ColorAttachmentPlan> colorAttachments;
    Opt<PassDepth> depthAttachment;
    UnavailableSurfacePolicy unavailableSurface{UnavailableSurfacePolicy::fail};
    std::vector<FrameDepthRead> frameDepthReads;
    std::vector<FrameColorRead> frameColorReads;
};

}  // namespace sl
