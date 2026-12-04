#pragma once

#include <vector>

#include "starlight/core/Core.hh"
#include "starlight/math/CameraMatrices.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/frontend/RenderScene.hh"

namespace sl {

struct RenderView {
    SurfaceHandle target;
    // Shared blocks selected by name from each item's shader reflection.
    std::vector<ShaderParameterBlock> parameters;
    Opt<CameraMatrices> camera;
    Vec2u drawableSize{};
};

struct RenderRequest {
    RenderScene scene;
    std::vector<RenderView> views;
    Vec4f clearColor{1.0f};
    // Every texture and sampler the frame may access, including indirect reads.
    ShaderResourceDependencies resources;
};

}  // namespace sl
