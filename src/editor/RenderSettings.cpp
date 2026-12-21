#include "RenderSettings.hh"

#include <algorithm>
#include <cmath>

#include "starlight/math/Math.hh"
#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/lighting/DirectionalShadowProjection.hh"
#include "starlight/renderer/postprocess/Bloom.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"
#include "viewport/ViewportCamera.hh"

namespace sl::editor {

Result<void> RenderSettings::validate() const {
    if (const auto valid =
            ToneMappingSettings{.exposure = exposure}.validateExposure();
        not valid) {
        return valid;
    }
    if (const auto valid = Bloom::validateStrength(bloomStrength); not valid) {
        return valid;
    }

    const bool resolutionsSupported =
        std::ranges::contains(directionalResolutions, directionalResolution) &&
        std::ranges::contains(pointResolutions, pointResolution);
    if (not resolutionsSupported) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Choose a supported shadow map resolution"
        );
    }

    const DepthTextureDescription directionalMap{
        .width = directionalResolution, .height = directionalResolution
    };
    if (const auto valid = directionalMap.validate(); not valid) {
        return valid;
    }

    const DepthTextureDescription pointMap{
        .width = pointResolution,
        .height = pointResolution,
        .shape = TextureShape::cube
    };
    if (const auto valid = pointMap.validate(); not valid) {
        return valid;
    }

    if (not std::isfinite(pointReceiverBias) || pointReceiverBias < 0.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Point shadow receiver bias must be finite and nonnegative"
        );
    }

    // Navigation changes the pose, but every Perspective uses this projection.
    const auto camera = ViewportCamera{}.camera().matrices(1.0f);
    if (not camera) {
        return Error::unexpected(camera.error());
    }
    const auto fit = DirectionalShadowProjection::fit(
        *camera, Vec3f{0.0f, 1.0f, 0.0f},
        {.shadowDistance = shadowDistance, .casterReach = casterReach}
    );
    if (not fit) {
        return Error::unexpected(fit.error());
    }
    return {};
}

}  // namespace sl::editor
