#pragma once

#include <kcore/Concepts.hh>

#include "starlight/math/CameraMatrices.hh"
#include "starlight/renderer/frame/RenderPath.hh"

namespace sl {

/// Linear HDR color. Density and falloff are per world unit. Density is
/// constant below baseHeight and decays exponentially above it along world Y.
struct HeightFogSettings {
    ShaderHandle shader;
    Vec3f color{1.0f};
    f32 density{0.0f};
    f32 baseHeight{0.0f};
    f32 heightFalloff{0.0f};
    f32 maxDistance{1000.0f};

    Result<void> validate() const;
};

class HeightFog : public kc::StaticClass {
   public:
    struct Inputs {
        FrameColorId color;
        FrameDepthId depth;
        CameraMatrices camera;
        PrimitiveHandle fullscreenTriangle;
    };

    /// Reads stored HDR color and depth from a finite perspective camera.
    static Result<FrameColorId> append(
        FramePlan& frame, const Inputs& inputs,
        const HeightFogSettings& settings
    );
};

}  // namespace sl
