#include "DrawParameters.hh"

#include <algorithm>
#include <cstring>
#include <string_view>

#include "FrameTextureParameters.hh"
#include "RenderPath.hh"

namespace sl {
namespace {

bool declaresParameter(const ShaderDescription& shader, std::string_view name) {
    return std::ranges::contains(shader.uniforms, name, &ShaderUniform::name);
}

void forEachBlock(
    const ShaderDescription& shader, const DrawGroup& group,
    std::span<const ShaderParameterBlock> passParameters, const auto& visit
) {
    for (const auto& block : group.parameters) {
        visit(block);
    }
    for (const auto& block : passParameters) {
        if (declaresParameter(shader, block.name)) {
            visit(block);
        }
    }
}

}  // namespace

std::vector<ShaderParameterBlock> DrawParameters::select(
    const ShaderDescription& shader, const DrawGroup& group,
    std::span<const ShaderParameterBlock> passParameters
) {
    std::vector<ShaderParameterBlock> blocks;
    blocks.reserve(group.parameters.size() + passParameters.size());
    forEachBlock(shader, group, passParameters, [&](const auto& block) {
        blocks.push_back(block);
    });
    return blocks;
}

Result<void> DrawParameters::validate(
    const ShaderDescription& shader, const DrawGroup& group,
    const PassPlan& pass
) {
    const auto& depthReads = pass.description.frameDepthReads;
    const auto& colorReads = pass.description.frameColorReads;
    std::vector<ShaderParameterValidator::BlockLayout> blocks;
    blocks.reserve(
        group.parameters.size() + pass.parameters.size() + depthReads.size() +
        colorReads.size()
    );
    forEachBlock(shader, group, pass.parameters, [&](const auto& block) {
        blocks.push_back({.name = block.name, .size = block.bytes.size()});
    });
    // Each draw binds all color reads but only the depth blocks it declares.
    const auto firstRead = blocks.size();
    for (const auto& read : depthReads) {
        if (not declaresParameter(shader, read.parameterName)) {
            continue;
        }
        const auto* element = std::get_if<DepthArrayElement>(&read.destination);
        const bool alreadyDeclared =
            element && std::ranges::contains(
                           std::span(blocks).subspan(firstRead),
                           std::string_view{read.parameterName},
                           &ShaderParameterValidator::BlockLayout::name
                       );
        if (alreadyDeclared) {
            continue;
        }
        blocks.push_back(
            {read.parameterName,
             sizeof(FrameDepthTextureIndex) * (element ? element->count : 1)}
        );
    }
    for (const auto& read : colorReads) {
        blocks.push_back({read.parameterName, sizeof(Vec4u)});
    }
    return ShaderParameterValidator::validateBlockLayouts(
        shader.uniforms, blocks
    );
}

Result<void> DrawParameters::bind(
    RenderPassEncoder& encoder, const ShaderDescription& shader,
    const DrawGroup& group, const PassInputs& pass
) {
    auto blocks = select(shader, group, pass.parameters);
    Opt<ShaderResourceDependencies> sampledFrameResources;
    for (const auto& binding : pass.textures) {
        const bool selected =
            std::holds_alternative<ColorTextureIndex>(binding.destination) ||
            declaresParameter(shader, binding.parameterName);
        if (not selected) {
            continue;
        }
        if (const auto* element =
                std::get_if<DepthArrayElement>(&binding.destination)) {
            const auto [index, count] = *element;
            if (index >= count || count > DepthArrayElement::maxCount) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Invalid depth array element"
                );
            }
            const auto size = count * sizeof(FrameDepthTextureIndex);
            auto it = std::ranges::find(
                blocks, binding.parameterName, &ShaderParameterBlock::name
            );
            if (it == blocks.end()) {
                blocks.push_back({Str{binding.parameterName}, Bytes(size)});
                it = std::prev(blocks.end());
            }
            if (it->bytes.size() != size) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument, "Invalid depth array size"
                );
            }
            const FrameDepthTextureIndex value{binding.texture.id, 1};
            std::memcpy(
                it->bytes.data() + index * sizeof(value), &value, sizeof(value)
            );
        } else {
            blocks.push_back(textureParameter(binding));
        }
        if (not sampledFrameResources) {
            sampledFrameResources = group.sampledResources;
        }
        const bool alreadySampled = std::ranges::contains(
            sampledFrameResources->textures, binding.texture
        );
        if (not alreadySampled) {
            sampledFrameResources->textures.push_back(binding.texture);
        }
    }
    const auto& dependencies =
        sampledFrameResources ? *sampledFrameResources : group.sampledResources;
    return encoder.setShaderParameters(blocks, dependencies);
}

}  // namespace sl
