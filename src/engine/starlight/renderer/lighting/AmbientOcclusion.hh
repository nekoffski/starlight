#pragma once

#include <kcore/Concepts.hh>
#include <memory>
#include <unordered_map>

#include "starlight/renderer/frame/RenderPath.hh"

namespace sl {

struct AmbientOcclusionSettings {
    ShaderHandle depthShader;
    // Map each rigid opaque program selected after shadows to its receiver.
    // Registered groups contribute camera depth regardless of shadow casting.
    std::unordered_map<ShaderHandle, ShaderHandle> receivers;
    f32 radius{0.5f};  // World units.
    f32 strength{0.65f};

    Result<void> validate() const;
};

class AmbientOcclusion : public kc::StaticClass {
   public:
    struct Draws {
        std::shared_ptr<const DrawGroupList> depth;
        std::shared_ptr<const DrawGroupList> receivers;
        ShaderParameterBlock parameters;
    };

    struct Inputs {
        const DrawGroupList& draws;
        const Opt<CameraMatrices>& camera;
        Vec2u size;
        const RenderPath::ShaderLookup& lookupShader;
        const AmbientOcclusionSettings& settings;
    };

    /// When no group participates, preparation succeeds with a null depth
    /// pointer.
    static Result<Draws> prepare(const Inputs& inputs);
};

}  // namespace sl
