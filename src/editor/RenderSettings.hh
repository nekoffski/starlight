#pragma once

#include <array>

#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/renderer/postprocess/Bloom.hh"

namespace sl::editor {

struct RenderSettings {
    static constexpr std::array<u32, 3> directionalResolutions{512, 1024, 2048};
    static constexpr std::array<u32, 3> pointResolutions{256, 512, 1024};

    bool hdrEnabled{true};
    f32 exposure{0.85f};

    bool bloomEnabled{false};
    f32 bloomStrength{BloomSettings{}.strength};

    bool shadowsEnabled{true};
    u32 directionalResolution{2048};
    f32 shadowDistance{11.0f};
    f32 casterReach{5.0f};

    bool pointShadowsEnabled{true};
    u32 pointResolution{ForwardPointShadowSettings{}.resolution};
    f32 pointReceiverBias{ForwardPointShadowSettings{}.receiverBias};

    bool boundingBoxesEnabled{false};

    Result<void> validate() const;
    bool operator==(const RenderSettings&) const = default;
};

}  // namespace sl::editor
