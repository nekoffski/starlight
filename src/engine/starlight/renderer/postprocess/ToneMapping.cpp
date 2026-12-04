#include "ToneMapping.hh"

#include <cmath>

namespace sl {

Result<ToneMappingPass> prepareToneMapping(
    SurfaceHandle destination, FrameColorId source, u64 firstItem,
    const ToneMappingSettings& settings
) {
    constexpr f32 minExposure = 1.0f / 16.0f;
    constexpr f32 maxExposure = 16.0f;
    const auto exposure = settings.exposure;
    if (not std::isfinite(exposure) || exposure < minExposure ||
        exposure > maxExposure) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Tone-mapping exposure must be finite and in [1/16, 16]"
        );
    }

    return ToneMappingPass{
        .pass =
            {
                .description =
                    {
                        .label = "Tone mapping",
                        .colorAttachments =
                            {{.target = destination,
                              .loadOp = LoadOp::discard,
                              .storeOp = StoreOp::store}},
                        .frameColorRead =
                            FrameColorRead{source, "sceneColorIndex"},
                    },
                .firstItem = firstItem,
                .itemCount = 1,
            },
        .item = {
            .primitives = {{.primitive = settings.fullscreenTriangle}},
            .shader = settings.shader,
            .parameters = {ShaderParameterBlock::fromValue(
                "toneMapping", Vec4f{exposure, 0.0f, 0.0f, 0.0f}
            )},
        },
    };
}

}  // namespace sl
