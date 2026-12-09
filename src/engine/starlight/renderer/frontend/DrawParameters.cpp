#include "DrawParameters.hh"

#include <algorithm>

namespace sl {
namespace {

bool declaresParameter(const ShaderDescription& shader, std::string_view name) {
    return std::ranges::contains(shader.uniforms, name, &ShaderUniform::name);
}

}  // namespace

std::vector<ShaderParameterBlock> DrawParameters::select(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const ShaderParameterBlock> passParameters
) {
    std::vector<ShaderParameterBlock> blocks;
    blocks.reserve(item.parameters.size() + passParameters.size());
    blocks.insert(blocks.end(), item.parameters.begin(), item.parameters.end());
    for (const auto& block : passParameters) {
        if (declaresParameter(shader, block.name)) {
            blocks.push_back(block);
        }
    }
    return blocks;
}

bool DrawParameters::selectsFrameTexture(
    const ShaderDescription& shader, FrameTextureKind kind,
    std::string_view parameterName
) {
    return kind == FrameTextureKind::color ||
           declaresParameter(shader, parameterName);
}

}  // namespace sl
