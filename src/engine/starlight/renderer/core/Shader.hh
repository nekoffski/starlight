#pragma once

#include <kcore/Concepts.hh>
#include <span>
#include <string_view>
#include <unordered_map>

#include "RenderResource.hh"
#include "ShaderDataLayout.hh"
#include "starlight/core/Error.hh"

namespace sl {

enum class ShaderStage { vertex, fragment, compute, geometry };

using ShaderEntryPoints = std::unordered_map<ShaderStage, Str>;

struct ShaderDescription {
    ShaderEntryPoints entryPoints;
    std::vector<Byte> byteCode;
    Opt<ShaderVertexInputs> vertexInputs;
    std::vector<ShaderUniform> uniforms;
    std::vector<ShaderResourceTable> resourceTables;

    Result<void> validateParameterNames() const;
};

class ShaderParameterValidator : public kc::StaticClass {
   public:
    struct BlockLayout {
        std::string_view name;
        u64 size;
    };

    // Each provided block must have a unique name present in the layout
    // and the expected byte size. Layout entries may be omitted.
    static Result<void> validateProvided(
        std::span<const ShaderUniform> layout,
        std::span<const ShaderParameterBlock> blocks
    );

    // Every layout entry must be supplied exactly once with the expected
    // byte size. Rejects missing, unknown and duplicate block names.
    static Result<void> validateAll(
        std::span<const ShaderUniform> layout,
        std::span<const ShaderParameterBlock> blocks
    );

    /// Validates block layouts when the bytes will be supplied at recording.
    static Result<void> validateBlockLayouts(
        std::span<const ShaderUniform> layout,
        std::span<const BlockLayout> blocks
    );
};

std::vector<ShaderParameterBlock> combineShaderParameterBlocks(
    std::span<const ShaderParameterBlock> draw,
    std::span<const ShaderParameterBlock> view
);

Str shaderStageToStr(ShaderStage stage);

Result<ShaderStage> shaderStageFromString(const Str& str);

}  // namespace sl
