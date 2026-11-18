#pragma once

#include <kcore/Concepts.hh>
#include <kcore/Enum.hh>
#include <span>
#include <unordered_map>

#include "RenderResource.hh"
#include "ShaderDataLayout.hh"
#include "starlight/core/Error.hh"

namespace sl {

enum class ShaderStage { vertex, fragment, compute, geometry };

struct ShaderModuleDescription {
    ShaderStage stage;
    Str entryPoint;
};

struct ShaderDescription {
    std::unordered_map<ShaderStage, ShaderModuleDescription> stages;
    std::vector<Byte> byteCode;
    Opt<ShaderVertexInputs> vertexInputs;
    std::vector<ShaderUniform> uniforms;
    std::vector<ShaderResourceTable> resourceTables;

    Result<void> validateParameterNames() const;
};

class ShaderParameterValidator : public kc::StaticClass {
   public:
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
};

std::vector<ShaderParameterBlock> combineShaderParameterBlocks(
    std::span<const ShaderParameterBlock> draw,
    std::span<const ShaderParameterBlock> view
);

KCORE_BIT_ENUM(ShaderStage);

Str shaderStageToStr(ShaderStage stage);

Result<ShaderStage> shaderStageFromString(const Str& str);

}  // namespace sl
