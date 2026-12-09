#include "Bloom.hh"

#include <cmath>
#include <string_view>
#include <utility>

namespace sl {
namespace {

struct BloomPassInputs {
    std::string_view label;
    FrameColorId source;
    FrameColorId output;
    u64 itemIndex;
    ShaderHandle shader;
};

BloomFilterPass makeBloomPass(
    const BloomPassInputs& inputs, const ColorTextureDescription& texture,
    PrimitiveHandle triangle
) {
    return {
        .texture = texture,
        .pass =
            {
                .description =
                    {
                        .label = Str{inputs.label},
                        .colorAttachments =
                            {{.target = inputs.output,
                              .loadOp = LoadOp::clear}},
                        .frameColorReads = {{inputs.source, "bloomSource"}},
                    },
                .batches = {{.firstItem = inputs.itemIndex, .itemCount = 1}},
            },
        .item = {
            .primitives = {{.primitive = triangle}},
            .shader = inputs.shader,
        },
    };
}

}  // namespace

Result<void> validateBloomStrength(f32 strength) {
    if (not std::isfinite(strength) || strength < 0.0f || strength > 1.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bloom strength must be finite and in [0, 1]"
        );
    }
    return {};
}

Result<BloomFilterPlan> prepareBloomFilter(
    const BloomFilterInputs& inputs, BloomFilterShaders shaders
) {
    if (inputs.source.value >= inputs.colorTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Undeclared bloom source"
        );
    }
    const auto& source = inputs.colorTextures[inputs.source.value];
    if (const auto r = source.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const ColorTextureDescription reduced{
        .width = (source.width + 1) / 2,
        .height = (source.height + 1) / 2,
    };

    const FrameColorId extractId{inputs.colorTextures.size()};
    const FrameColorId horizontalId{extractId.value + 1};
    const FrameColorId verticalId{horizontalId.value + 1};

    const BloomPassInputs extractInputs{
        .label = "Bloom extract",
        .source = inputs.source,
        .output = extractId,
        .itemIndex = inputs.firstItem,
        .shader = shaders.extract,
    };
    const BloomPassInputs horizontalInputs{
        .label = "Bloom blur horizontal",
        .source = extractId,
        .output = horizontalId,
        .itemIndex = inputs.firstItem + 1,
        .shader = shaders.blur,
    };
    const BloomPassInputs verticalInputs{
        .label = "Bloom blur vertical",
        .source = horizontalId,
        .output = verticalId,
        .itemIndex = inputs.firstItem + 2,
        .shader = shaders.blur,
    };
    auto extract =
        makeBloomPass(extractInputs, reduced, inputs.fullscreenTriangle);
    auto horizontal =
        makeBloomPass(horizontalInputs, reduced, inputs.fullscreenTriangle);
    horizontal.item.parameters.push_back(
        ShaderParameterBlock::fromValue("bloomAxis", Vec4i{1, 0, 0, 0})
    );
    auto vertical =
        makeBloomPass(verticalInputs, reduced, inputs.fullscreenTriangle);
    vertical.item.parameters.push_back(
        ShaderParameterBlock::fromValue("bloomAxis", Vec4i{0, 1, 0, 0})
    );
    return BloomFilterPlan{
        .passes =
            {std::move(extract), std::move(horizontal), std::move(vertical)},
        .output = verticalId,
    };
}

}  // namespace sl
