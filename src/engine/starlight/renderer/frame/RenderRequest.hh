#pragma once

#include <vector>

#include "RenderScene.hh"
#include "starlight/core/Core.hh"
#include "starlight/math/CameraMatrices.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/RenderResource.hh"
#include "starlight/renderer/core/Texture.hh"

namespace sl {

struct RenderView {
    SurfaceHandle target;
    // Shared blocks selected by name from each item's shader reflection.
    std::vector<ShaderParameterBlock> parameters;
    Opt<CameraMatrices> camera;
    Vec2u drawableSize{};
};

// World-space box and display color captured when the request is built.
struct BoundingBoxDraw {
    Vec3f center;
    Vec3f halfExtents;
    Vec4f color;
};

struct BoundingBoxDraws {
    PrimitiveHandle primitive;
    ShaderHandle shader;
    std::vector<BoundingBoxDraw> boxes;
};

struct RenderRequest {
    RenderScene scene;
    std::vector<RenderView> views;
    Vec4f clearColor{1.0f};
    // Every texture and sampler the frame may access, including indirect reads.
    ShaderResourceDependencies resources;
    BoundingBoxDraws boundingBoxes;
};

}  // namespace sl
