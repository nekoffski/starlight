#include "Shader.hh"

#include <algorithm>
#include <ranges>
#include <string_view>
#include <unordered_set>

namespace sl {

Result<void> ShaderInterfaceView::validateSampledResourceIndex(
    ShaderResourceKind kind, u32 index, bool requireArray
) const {
    bool hasArray = false;
    for (const auto& table : resourceTables) {
        for (const auto& array : table.arrays) {
            if (array.kind != kind) {
                continue;
            }
            hasArray = true;
            if (index >= array.count) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Sampled resource index exceeds shader array capacity"
                );
            }
        }
    }
    if (requireArray && not hasArray) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader lacks sampled resource array"
        );
    }
    return {};
}

Result<void> ShaderDescription::validateParameterNames() const {
    std::unordered_set<std::string_view> names;
    for (const auto& uniform : uniforms) {
        const bool validName =
            not uniform.name.empty() && names.insert(uniform.name).second;
        if (not validName) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid shader parameter name: {}", uniform.name
            );
        }
    }
    return {};
}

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

auto blockLayouts(std::span<const ShaderParameterBlock> blocks) {
    const auto layoutOf = [](const ShaderParameterBlock& block) {
        return ShaderParameterValidator::BlockLayout{
            .name = block.name, .size = block.bytes.size()
        };
    };
    return blocks | std::views::transform(layoutOf);
}

Result<void> validateBlocks(
    std::span<const ShaderUniform> layout,
    const std::ranges::sized_range auto& blocks, bool requireAll
) {
    std::unordered_set<std::string_view> names;
    names.reserve(std::ranges::size(blocks));
    for (const auto& block : blocks) {
        const auto parameter =
            std::ranges::find(layout, block.name, &ShaderUniform::name);
        if (parameter == layout.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unknown shader parameter block: {}", block.name
            );
        }
        if (block.size != parameter->size) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Shader parameter block size mismatch for {}: expected {}, got "
                "{}",
                block.name, parameter->size, block.size
            );
        }
        if (not names.insert(block.name).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate shader parameter block: {}", block.name
            );
        }
    }
    if (not requireAll) {
        return {};
    }
    for (const auto& parameter : layout) {
        if (not names.contains(parameter.name)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Missing shader parameter block: {}", parameter.name
            );
        }
    }
    return {};
}

}  // namespace

Result<void> ShaderParameterValidator::validateProvided(
    std::span<const ShaderUniform> layout,
    std::span<const ShaderParameterBlock> blocks
) {
    return validateBlocks(layout, blockLayouts(blocks), /*requireAll=*/false);
}

Result<void> ShaderParameterValidator::validateAll(
    std::span<const ShaderUniform> layout,
    std::span<const ShaderParameterBlock> blocks
) {
    return validateBlocks(layout, blockLayouts(blocks), /*requireAll=*/true);
}

Result<void> ShaderParameterValidator::validateBlockLayouts(
    std::span<const ShaderUniform> layout, std::span<const BlockLayout> blocks
) {
    return validateBlocks(layout, blocks, /*requireAll=*/true);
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
