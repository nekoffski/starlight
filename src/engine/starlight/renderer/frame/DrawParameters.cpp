#include "DrawParameters.hh"

#include <algorithm>
#include <string_view>

#include "FrameTextureParameters.hh"
#include "RenderPath.hh"

namespace sl {
namespace {

bool declaresParameter(const ShaderDescription& shader, std::string_view name) {
    return std::ranges::contains(shader.uniforms, name, &ShaderUniform::name);
}

void forEachBlock(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const ShaderParameterBlock> passParameters, const auto& visit
) {
    for (const auto& block : item.parameters) {
        visit(block);
    }
    for (const auto& block : passParameters) {
        if (declaresParameter(shader, block.name)) {
            visit(block);
        }
    }
}

// Each draw must bind every declared color read. Depth reads apply only to
// shaders that declare the named block.
bool selectsFrameTexture(
    const ShaderDescription& shader, FrameTextureKind kind,
    std::string_view name
) {
    return kind == FrameTextureKind::color || declaresParameter(shader, name);
}

}  // namespace

std::vector<ShaderParameterBlock> DrawParameters::select(
    const ShaderDescription& shader, const RenderItem& item,
    std::span<const ShaderParameterBlock> passParameters
) {
    std::vector<ShaderParameterBlock> blocks;
    blocks.reserve(item.parameters.size() + passParameters.size());
    forEachBlock(shader, item, passParameters, [&](const auto& block) {
        blocks.push_back(block);
    });
    return blocks;
}

Result<void> DrawParameters::validate(
    const ShaderDescription& shader, const RenderItem& item,
    const PassPlan& pass
) {
    const auto& depthReads = pass.description.frameDepthReads;
    const auto& colorReads = pass.description.frameColorReads;
    std::vector<ShaderParameterValidator::BlockLayout> blocks;
    blocks.reserve(
        item.parameters.size() + pass.parameters.size() + depthReads.size() +
        colorReads.size()
    );
    forEachBlock(shader, item, pass.parameters, [&](const auto& block) {
        blocks.push_back({.name = block.name, .size = block.bytes.size()});
    });
    const auto appendRead = [&](FrameTextureKind kind, std::string_view name,
                                u64 size) {
        if (selectsFrameTexture(shader, kind, name)) {
            blocks.push_back({.name = name, .size = size});
        }
    };
    for (const auto& read : depthReads) {
        appendRead(
            FrameTextureKind::depth, read.parameterName,
            sizeof(FrameDepthTextureIndex)
        );
    }
    for (const auto& read : colorReads) {
        appendRead(FrameTextureKind::color, read.parameterName, sizeof(Vec4u));
    }
    return ShaderParameterValidator::validateBlockLayouts(
        shader.uniforms, blocks
    );
}

Result<void> DrawParameters::bind(
    RenderPassEncoder& encoder, const ShaderDescription& shader,
    const RenderItem& item, const PassInputs& pass
) {
    auto blocks = select(shader, item, pass.parameters);
    Opt<ShaderResourceDependencies> sampledFrameResources;
    for (const auto& binding : pass.textures) {
        const bool selected =
            selectsFrameTexture(shader, binding.kind, binding.parameterName);
        if (not selected) {
            continue;
        }
        blocks.push_back(textureParameter(binding));
        if (not sampledFrameResources) {
            sampledFrameResources = item.sampledResources;
        }
        const bool alreadySampled = std::ranges::contains(
            sampledFrameResources->textures, binding.texture
        );
        if (not alreadySampled) {
            sampledFrameResources->textures.push_back(binding.texture);
        }
    }
    const auto& dependencies =
        sampledFrameResources ? *sampledFrameResources : item.sampledResources;
    return encoder.setShaderParameters(blocks, dependencies);
}

}  // namespace sl
