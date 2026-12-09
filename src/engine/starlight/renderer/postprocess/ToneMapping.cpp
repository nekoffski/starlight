#include "ToneMapping.hh"

#include <cmath>

#include "Bloom.hh"

namespace sl {

Result<void> ToneMappingSettings::validateExposure() const {
    constexpr f32 minExposure = 1.0f / 16.0f;
    constexpr f32 maxExposure = 16.0f;
    if (not std::isfinite(exposure) || exposure < minExposure ||
        exposure > maxExposure) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Tone-mapping exposure must be finite and in [1/16, 16]"
        );
    }

    return {};
}

Result<ToneMappingPass> prepareToneMapping(
    const ToneMappingInputs& inputs, const ToneMappingSettings& settings
) {
    if (const auto r = settings.validateExposure(); not r) {
        return Error::unexpected(r.error());
    }
    if (const auto r = Bloom::validateStrength(inputs.bloomStrength); not r) {
        return Error::unexpected(r.error());
    }

    return ToneMappingPass{
        .pass =
            {
                .description =
                    {
                        .label = "Tone mapping",
                        .colorAttachments =
                            {{.target = inputs.destination,
                              .loadOp = LoadOp::discard,
                              .storeOp = StoreOp::store}},
                        .frameColorReads =
                            {{inputs.sceneColor, "sceneColorIndex"},
                             {inputs.bloomColor, "bloomColorIndex"}},
                    },
                .batches = {{.firstItem = inputs.firstItem, .itemCount = 1}},
            },
        .item = {
            .primitives = {{.primitive = settings.fullscreenTriangle}},
            .shader = settings.shader,
            .parameters = {ShaderParameterBlock::fromValue(
                "toneMapping",
                Vec4f{settings.exposure, inputs.bloomStrength, 0.0f, 0.0f}
            )},
        },
    };
}

}  // namespace sl
