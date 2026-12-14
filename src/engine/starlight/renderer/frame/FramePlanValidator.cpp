#include "FramePlanValidator.hh"

#include <algorithm>
#include <ranges>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "DrawParameters.hh"
#include "graph/FramePassValidation.hh"
#include "starlight/renderer/primitives/PrimitivePool.hh"
#include "starlight/renderer/rhi/RenderDevice.hh"

namespace sl {
namespace {

Result<void> validatePassParameterNames(const PassPlan& pass) {
    std::unordered_set<std::string_view> names;
    const auto& description = pass.description;
    names.reserve(
        pass.parameters.size() + description.frameDepthReads.size() +
        description.frameColorReads.size()
    );
    const auto validateName = [&](const Str& name) -> Result<void> {
        if (not names.insert(name).second) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Duplicate view parameter block: {}", name
            );
        }
        return {};
    };
    for (const auto& block : pass.parameters) {
        if (const auto r = validateName(block.name); not r) {
            return r;
        }
    }
    struct DepthArray {
        u32 count;
        TextureShape shape;
        std::unordered_set<u32> indices;
    };
    std::unordered_map<std::string_view, DepthArray> arrays;
    for (const auto& read : description.frameDepthReads) {
        if (const auto* element =
                std::get_if<DepthArrayElement>(&read.destination)) {
            const auto [it, first] = arrays.try_emplace(
                read.parameterName,
                DepthArray{element->count, read.expectedShape, {}}
            );
            auto& array = it->second;
            const bool matchesLayout = element->count == array.count &&
                                       read.expectedShape == array.shape;
            const bool isNewIndex = array.indices.insert(element->index).second;
            if (not matchesLayout || not isNewIndex) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Conflicting depth array elements"
                );
            }
            if (not first) {
                continue;
            }
        }
        if (read.parameterName.empty()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame depth read requires a parameter name"
            );
        }
        if (const auto r = validateName(read.parameterName); not r) {
            return r;
        }
    }
    for (const auto& read : description.frameColorReads) {
        if (const auto r = validateName(read.parameterName); not r) {
            return r;
        }
    }
    return {};
}

Result<void> validateFrameTextureTable(
    const ShaderDescription& shader, ShaderResourceKind kind, u32 count
) {
    bool hasArray = false;
    for (const auto& table : shader.resourceTables) {
        for (const auto& array : table.arrays) {
            if (array.kind != kind) {
                continue;
            }
            if (array.count < count || array.count > resourceTableCapacity) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Frame {} texture array cannot cover the texture table",
                    kind == ShaderResourceKind::colorTexture ? "color" : "depth"
                );
            }
            hasArray = true;
        }
    }
    if (not hasArray) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            kind == ShaderResourceKind::colorTexture
                ? "Frame color read requires a color texture array"
                : "Frame depth read requires a matching depth texture array"
        );
    }
    return {};
}

Result<void> validateSampledResourceIndex(
    const ShaderDescription& shader, ShaderResourceKind kind, u32 index,
    bool requireArray = true
) {
    bool hasArray = false;
    for (const auto& table : shader.resourceTables) {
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

}  // namespace

FramePlanValidator::FramePlanValidator(
    RenderDevice& device, PrimitivePool& primitives, u32 maxTextures
)
    : m_device(device),
      m_primitivePool(primitives),
      m_maxTextures(maxTextures) {}

Result<void> FramePlanValidator::validate(const FramePlan& frame) const {
    if (const auto& drawable = frame.requiredDrawable) {
        if (drawable->size.x == 0 || drawable->size.y == 0 ||
            not m_device.hasSurface(drawable->surface)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid required frame drawable"
            );
        }
    }
    // Faces of one cube share a slot. Count only referenced outputs, since
    // custom paths may declare textures that are never acquired.
    std::unordered_set<u32> persistent;
    for (const auto& texture : frame.resources.textures) {
        persistent.insert(texture.id);
    }
    std::unordered_set<u64> depthOutputs;
    std::unordered_set<u64> colorOutputs;
    FramePassValidation attachments{frame.colorTextures, frame.depthTextures};
    for (const auto& pass : frame.passes) {
        if (const auto r = attachments.validateColor(pass.description); not r) {
            return r;
        }
        const auto depthFormat = attachments.validateDepth(pass.description);
        if (not depthFormat) {
            return Error::unexpected(depthFormat.error());
        }
        if (const auto& depth = pass.description.depthAttachment) {
            if (const auto target = depth->frameSubresource()) {
                depthOutputs.insert(target->id.value);
            }
        }
        for (const auto& color : pass.description.colorAttachments) {
            if (const auto* id = std::get_if<FrameColorId>(&color.target)) {
                colorOutputs.insert(id->value);
            }
        }
        const auto r = validatePass(pass, *depthFormat);
        if (not r) {
            return r;
        }
    }

    const auto textureCount =
        depthOutputs.size() + colorOutputs.size() + persistent.size();
    const auto capacity = std::min<u32>(m_maxTextures, resourceTableCapacity);
    if (textureCount > capacity) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame exceeds texture table capacity"
        );
    }
    if (const auto r = m_device.validateResources(frame.resources); not r) {
        return r;
    }

    // Geometry and persistent dependencies are common to every use of a
    // list. Parameter validation still needs the inputs of each pass.
    std::unordered_map<
        const DrawGroupList*, std::vector<const ShaderDescription*>>
        listShaders;
    for (const auto& pass : frame.passes) {
        for (const auto& list : pass.drawLists) {
            const auto [entry, inserted] =
                listShaders.try_emplace(list.draws.get());
            auto& shaders = entry->second;
            if (inserted) {
                shaders.reserve(list.draws->groups.size());
                for (const auto& group : list.draws->groups) {
                    const auto shader = validateGroup(group, frame.resources);
                    if (not shader) {
                        return Error::unexpected(shader.error());
                    }
                    shaders.push_back(*shader);
                }
            }

            for (const auto& [group, shader] :
                 std::views::zip(list.draws->groups, shaders)) {
                if (const auto r = validateDrawParameters(*shader, group, pass);
                    not r) {
                    return r;
                }
            }
        }
    }
    return {};
}

Result<void> FramePlanValidator::validatePass(
    const PassPlan& pass, Opt<DepthFormat> depthFormat
) const {
    const auto& description = pass.description;
    const bool hasColor = not description.colorAttachments.empty();
    if (not hasColor && not description.depthAttachment) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Render pass requires an attachment"
        );
    }
    for (const auto& list : pass.drawLists) {
        if (not list.draws) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Pass draw list is missing its groups"
            );
        }
        if (const auto r = list.depth.validate(depthFormat); not r) {
            return r;
        }
    }
    for (const auto& attachment : description.colorAttachments) {
        const auto* surface = std::get_if<SurfaceHandle>(&attachment.target);
        if (surface && not m_device.hasSurface(*surface)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid view surface"
            );
        }
    }

    return validatePassParameterNames(pass);
}

Result<const ShaderDescription*> FramePlanValidator::validateGroup(
    const DrawGroup& group, const ShaderResourceDependencies& frameResources
) const {
    if (not frameResources.containsAll(group.sampledResources)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Draw samples resources missing from the frame dependencies"
        );
    }

    const auto* shader = m_device.getShaderDescription(group.shader);
    if (not shader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shader dependency"
        );
    }

    if (const auto r = validateSampledResourceBindings(group, *shader); not r) {
        return Error::unexpected(r.error());
    }

    for (const auto& draw : group.primitives) {
        if (const auto r = validatePrimitive(*shader, draw); not r) {
            return Error::unexpected(r.error());
        }
    }
    return shader;
}

Result<void> FramePlanValidator::validateSampledResourceBindings(
    const DrawGroup& group, const ShaderDescription& shader
) const {
    for (const auto& requirement : group.textureRequirements) {
        if (not std::ranges::contains(
                group.sampledResources.textures, requirement.texture
            )) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Texture kind requirement needs a declared draw dependency"
            );
        }
        const auto kind = m_device.sampledTextureKind(requirement.texture);
        if (not kind) {
            return Error::unexpected(kind.error());
        }
        if (*kind != requirement.kind) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Sampled texture kind mismatch"
            );
        }

        const auto r =
            validateSampledResourceIndex(shader, *kind, requirement.texture.id);
        if (not r) {
            return r;
        }
    }
    const bool requireSamplerArray = not group.textureRequirements.empty();
    for (const auto sampler : group.sampledResources.samplers) {
        const auto r = validateSampledResourceIndex(
            shader, ShaderResourceKind::sampler, sampler.id, requireSamplerArray
        );
        if (not r) {
            return r;
        }
    }
    return {};
}

Result<void> FramePlanValidator::validateDrawParameters(
    const ShaderDescription& shader, const DrawGroup& group,
    const PassPlan& pass
) const {
    if (not pass.description.frameColorReads.empty()) {
        const auto count = std::min<u32>(m_maxTextures, resourceTableCapacity);
        if (const auto r = validateFrameTextureTable(
                shader, ShaderResourceKind::colorTexture, count
            );
            not r) {
            return r;
        }
    }
    for (const auto& read : pass.description.frameDepthReads) {
        const bool usesDepthArray =
            std::holds_alternative<DepthArrayElement>(read.destination) &&
            std::ranges::contains(
                shader.uniforms, read.parameterName, &ShaderUniform::name
            );
        if (not usesDepthArray) {
            continue;
        }
        const auto kind = read.expectedShape == TextureShape::cube
                              ? ShaderResourceKind::depthCube
                              : ShaderResourceKind::depthTexture;
        const auto capacity =
            std::min<u32>(m_maxTextures, resourceTableCapacity);
        if (const auto r = validateFrameTextureTable(shader, kind, capacity);
            not r) {
            return r;
        }
    }
    return DrawParameters::validate(shader, group, pass);
}

Result<void> FramePlanValidator::validatePrimitive(
    const ShaderDescription& shader, const PrimitiveDraw& draw
) const {
    const auto* geometry = m_primitivePool.getPrimitive(draw.primitive);
    if (not geometry) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid primitive dependency"
        );
    }

    const auto indices = geometry->resolveIndexRange(draw.indexRange);
    if (not indices) {
        return Error::unexpected(indices.error());
    }
    if (not shader.vertexInputs) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader does not declare vertex inputs"
        );
    }

    return validateVertexCompatibility(
        geometry->vertexLayout, *shader.vertexInputs
    );
}

}  // namespace sl
