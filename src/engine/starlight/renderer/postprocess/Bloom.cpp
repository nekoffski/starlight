#include "Bloom.hh"

#include <cmath>
#include <kcore/Functional.hh>
#include <string_view>
#include <utility>

namespace sl {

Result<void> Bloom::validateStrength(f32 strength) {
    if (not std::isfinite(strength) || strength < 0.0f || strength > 1.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bloom strength must be finite and in [0, 1]"
        );
    }
    return {};
}

Result<FrameColorId> Bloom::append(FramePlan& frame, const Inputs& inputs) {
    if (inputs.source.value >= frame.colorTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Undeclared bloom source"
        );
    }
    const auto& sourceTexture = frame.colorTextures[inputs.source.value];
    if (const auto r = sourceTexture.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const ColorTextureDescription reduced{
        .width = (sourceTexture.width + 1) / 2,
        .height = (sourceTexture.height + 1) / 2,
    };

    const auto colorCount = frame.colorTextures.size();
    const auto itemCount = frame.items.size();
    const auto passCount = frame.passes.size();
    // Discard the whole filter chain if an allocation fails during assembly.
    KCORE_NAMED_DEFER(rollback) {
        frame.passes.resize(passCount);
        frame.items.resize(itemCount);
        frame.colorTextures.resize(colorCount);
    };

    const auto appendPass = [&frame, &reduced, &inputs](
                                std::string_view label, FrameColorId input,
                                ShaderHandle shader,
                                std::vector<ShaderParameterBlock> parameters
                            ) {
        const FrameColorId output{frame.colorTextures.size()};
        const auto firstItem = frame.items.size();
        frame.colorTextures.push_back(reduced);
        frame.items.push_back({
            .primitives = {{.primitive = inputs.fullscreenTriangle}},
            .shader = shader,
            .parameters = std::move(parameters),
        });
        frame.passes.push_back({
            .description =
                {
                    .label = Str{label},
                    .colorAttachments =
                        {{.target = output, .loadOp = LoadOp::clear}},
                    .frameColorReads = {{input, "bloomSource"}},
                },
            .batches = {{.firstItem = firstItem, .itemCount = 1}},
        });
        return output;
    };

    const auto extract =
        appendPass("Bloom extract", inputs.source, inputs.shaders.extract, {});
    const auto horizontal = appendPass(
        "Bloom blur horizontal", extract, inputs.shaders.blur,
        {ShaderParameterBlock::fromValue("bloomAxis", Vec4i{1, 0, 0, 0})}
    );
    const auto vertical = appendPass(
        "Bloom blur vertical", horizontal, inputs.shaders.blur,
        {ShaderParameterBlock::fromValue("bloomAxis", Vec4i{0, 1, 0, 0})}
    );
    rollback.dismiss();
    return vertical;
}

}  // namespace sl
