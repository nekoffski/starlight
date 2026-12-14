#pragma once

#include <functional>
#include <memory>

#include "RenderRequest.hh"
#include "graph/FramePass.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"

namespace sl {

/// Several passes can share these groups. A queued frame must see the same
/// draws it validated, even if its producer keeps a pointer to the list.
struct DrawGroupList {
    const std::vector<DrawGroup> groups;
};

/// Applies pass-local depth state to a list that several passes can share.
struct PassDrawList {
    std::shared_ptr<const DrawGroupList> draws;
    DepthState depth;
};

/// The draw lists run in order with the same attachments and pass parameters.
struct PassPlan {
    FramePassDescription description;
    std::vector<ShaderParameterBlock> parameters;
    std::vector<PassDrawList> drawLists;
};

/// Captures the surface size used when planning offscreen attachments.
/// Recording compares it with the acquired drawable before using those sizes.
struct DrawableExtent {
    SurfaceHandle surface;
    Vec2u size;
};

/// Owns the passes and frame texture descriptions from preparation through
/// recording. The queued plan survives a busy frame slot,
/// and recording resolves its texture IDs when a slot is available.
struct FramePlan {
    std::vector<PassPlan> passes;
    // FrameDepthId is an index into this list.
    std::vector<DepthTextureDescription> depthTextures;
    ShaderResourceDependencies resources;
    // FrameColorId is an index into this list.
    std::vector<ColorTextureDescription> colorTextures;
    // Drop this frame if the acquired drawable differs from the view snapshot.
    Opt<DrawableExtent> requiredDrawable;
};

class RenderPath {
   public:
    using ShaderLookup = std::function<const ShaderDescription*(ShaderHandle)>;

    /// Valid only for this preparation call on the render worker.
    struct PrepareContext {
        ShaderLookup lookupShader;
        ForwardLightLimits limits{};
    };
    virtual ~RenderPath() = default;

    virtual Result<FramePlan> prepare(
        RenderRequest request, const PrepareContext& context
    ) const = 0;
};

}  // namespace sl
