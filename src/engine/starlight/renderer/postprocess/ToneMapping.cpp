#include "ToneMapping.hh"

#include <cmath>
#include <kcore/Functional.hh>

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

Result<void> ToneMapping::append(
    FramePlan& frame, const Inputs& inputs, const ToneMappingSettings& settings
) {
    if (const auto r = settings.validateExposure(); not r) {
        return Error::unexpected(r.error());
    }
    if (const auto r = Bloom::validateStrength(inputs.bloomStrength); not r) {
        return Error::unexpected(r.error());
    }

    const auto firstItem = frame.items.size();
    frame.items.push_back({
        .primitives = {{.primitive = settings.fullscreenTriangle}},
        .shader = settings.shader,
        .parameters = {ShaderParameterBlock::fromValue(
            "toneMapping",
            Vec4f{settings.exposure, inputs.bloomStrength, 0.0f, 0.0f}
        )},
    });
    // Keep the draw and pass paired if the pass allocation fails.
    KCORE_NAMED_DEFER(rollbackDraw) { frame.items.pop_back(); };
    frame.passes.push_back({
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
        .batches = {{.firstItem = firstItem, .itemCount = 1}},
    });
    rollbackDraw.dismiss();
    return {};
}

}  // namespace sl
