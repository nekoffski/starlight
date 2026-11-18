#include "Shader.hh"

#include <algorithm>
#include <string_view>
#include <unordered_set>

namespace sl {

std::vector<ShaderParameterBlock> combineShaderParameterBlocks(
    std::span<const ShaderParameterBlock> draw,
    std::span<const ShaderParameterBlock> view
) {
    std::vector<ShaderParameterBlock> blocks;
    blocks.reserve(draw.size() + view.size());
    blocks.insert(blocks.end(), draw.begin(), draw.end());
    blocks.insert(blocks.end(), view.begin(), view.end());
    return blocks;
}

namespace {

template <typename Parameter>
Result<void> validateParameters(
    std::span<const Parameter> layout,
    std::span<const ShaderParameterBlock> blocks, bool requireComplete
) {
    std::unordered_set<std::string_view> names;
    names.reserve(blocks.size());
    for (const auto& block : blocks) {
        const auto parameter =
            std::ranges::find(layout, block.name, &Parameter::name);
        if (parameter == layout.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unknown shader parameter block: {}", block.name
            );
        }
        if (block.bytes.size() != parameter->size) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Shader parameter block size mismatch for {}: expected {}, got "
                "{}",
                block.name, parameter->size, block.bytes.size()
            );
        }
        if (not names.insert(block.name).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate shader parameter block: {}", block.name
            );
        }
    }
    if (requireComplete) {
        for (const auto& parameter : layout) {
            if (not names.contains(parameter.name)) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Missing shader parameter block: {}", parameter.name
                );
            }
        }
    }
    return {};
}

}  // namespace

Result<void> ShaderParameterValidator::validateProvided(
    std::span<const ShaderParameterLayout> layout,
    std::span<const ShaderParameterBlock> blocks
) {
    return validateParameters(layout, blocks, false);
}

Result<void> ShaderParameterValidator::validateAll(
    std::span<const ShaderParameterLayout> layout,
    std::span<const ShaderParameterBlock> blocks
) {
    return validateParameters(layout, blocks, true);
}

Result<void> ShaderParameterValidator::validateAll(
    std::span<const ShaderUniform> uniforms,
    std::span<const ShaderParameterBlock> blocks
) {
    return validateParameters(uniforms, blocks, true);
}

Str shaderStageToStr(ShaderStage stage) {
    switch (stage) {
        case ShaderStage::vertex:
            return "vertex";
        case ShaderStage::fragment:
            return "fragment";
        case ShaderStage::compute:
            return "compute";
        case ShaderStage::geometry:
            return "geometry";
    }
    std::unreachable();
}

Result<ShaderStage> shaderStageFromString(const Str& str) {
    if (str == "vertex") {
        return ShaderStage::vertex;
    } else if (str == "fragment") {
        return ShaderStage::fragment;
    } else if (str == "compute") {
        return ShaderStage::compute;
    } else if (str == "geometry") {
        return ShaderStage::geometry;
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Invalid shader module stage: {}", str
    );
}

}  // namespace sl
