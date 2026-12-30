#include "AmbientOcclusion.hh"

#include <algorithm>
#include <cmath>
#include <memory>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"

namespace sl {
namespace {

// Matches AmbientOcclusionParameters in ambient_occlusion.slangh.
struct AmbientOcclusionParameters {
    Mat4f clipToView;
    // Reciprocal dimensions and projected radius at unit depth.
    Vec4f viewport;
    Vec4f radiusAndStrength;
};

Result<ShaderParameterBlock> makeParameters(
    const Opt<CameraMatrices>& camera, Vec2u size,
    const AmbientOcclusionSettings& settings
) {
    if (not camera || not camera->hasFinitePerspective() || size.x == 0 ||
        size.y == 0) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid ambient occlusion view"
        );
    }

    const auto& projection = camera->viewToClip;
    const Mat4f clipToView{glm::inverse(Mat4d{projection})};
    const Vec2f dimensions{size};
    const Vec2f scale{projection[0].x, projection[1].y};
    const auto footprint =
        glm::abs(scale) * dimensions * (0.5f * settings.radius);
    if (not isFinite(clipToView) || not isFinite(footprint) ||
        clipToView[3].w + clipToView[2].w <= 0) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Ambient occlusion projection out of range"
        );
    }

    const AmbientOcclusionParameters parameters{
        .clipToView = clipToView,
        .viewport = {1.0f / dimensions, footprint},
        .radiusAndStrength = {settings.radius, settings.strength, 0, 0},
    };
    return ShaderParameterBlock::fromValue("ambientOcclusion", parameters);
}

bool validDepthShader(const ShaderDescription& shader) {
    const bool vertexOnly = shader.entryPoints.size() == 1 &&
                            shader.entryPoints.contains(ShaderStage::vertex);
    if (not vertexOnly || not shader.resourceTables.empty()) {
        return false;
    }

    constexpr ShaderParameterValidator::BlockLayout layout[]{
        {"view", sizeof(CameraMatrices)},
        {TransformParameters::blockName, sizeof(TransformParameters)},
    };
    const auto blocks =
        ShaderParameterValidator::validateBlockLayouts(shader.uniforms, layout);
    return blocks.has_value();
}

bool validReceiver(
    const ShaderDescription& source, const ShaderDescription& receiver
) {
    if (source.vertexInputs != receiver.vertexInputs ||
        not receiver.entryPoints.contains(ShaderStage::fragment) ||
        not receiver.entryPoints.contains(ShaderStage::vertex)) {
        return false;
    }

    std::vector<ShaderParameterValidator::BlockLayout> layout{
        {"ambientOcclusion", sizeof(AmbientOcclusionParameters)},
        {"ambientDepthIndex", sizeof(FrameDepthTextureIndex)},
    };
    for (const auto& uniform : source.uniforms) {
        layout.push_back({uniform.name, uniform.size});
    }
    const auto blocks = ShaderParameterValidator::validateBlockLayouts(
        receiver.uniforms, layout
    );
    // The frame graph resolves a texture slot at recording time.
    const auto depth = receiver.interface().validateSampledResourceIndex(
        ShaderResourceKind::depthTexture, resourceTableCapacity - 1, true
    );
    return blocks && depth;
}

Result<void> validatePrograms(
    const AmbientOcclusionSettings& settings,
    const RenderPath::ShaderLookup& lookup, std::span<const DrawGroup> groups
) {
    const auto* depth = lookup ? lookup(settings.depthShader) : nullptr;
    if (not depth || not validDepthShader(*depth)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid ambient depth shader"
        );
    }
    for (const auto& [source, receiver] : settings.receivers) {
        const auto usesSource = [source](const DrawGroup& group) {
            return group.shader == source && not group.primitives.empty();
        };
        if (not std::ranges::any_of(groups, usesSource)) {
            continue;
        }
        const auto* original = lookup(source);
        const auto* replacement = lookup(receiver);
        if (not original || not replacement ||
            not validReceiver(*original, *replacement)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid ambient occlusion receiver"
            );
        }
    }
    return {};
}

}  // namespace

Result<void> AmbientOcclusionSettings::validate() const {
    const bool validRange =
        std::isfinite(radius) && radius > 0 && strength >= 0 && strength <= 1;
    if (not validRange || not depthShader.valid() || receivers.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid ambient occlusion settings"
        );
    }
    for (const auto& [source, receiver] : receivers) {
        if (not source.valid() || not receiver.valid() || source == receiver) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid ambient occlusion shader mapping"
            );
        }
    }
    return {};
}

Result<AmbientOcclusion::Draws> AmbientOcclusion::prepare(
    const Inputs& inputs
) {
    const auto& [draws, camera, size, lookupShader, settings] = inputs;
    const auto participates = [&](const DrawGroup& group) {
        return not group.primitives.empty() &&
               settings.receivers.contains(group.shader);
    };
    if (std::ranges::none_of(draws.groups, participates)) {
        return Draws{};
    }
    auto parameters = makeParameters(camera, size, settings);
    if (not parameters) {
        return Error::unexpected(parameters.error());
    }
    if (const auto r = validatePrograms(settings, lookupShader, draws.groups);
        not r) {
        return Error::unexpected(r.error());
    }

    std::vector<DrawGroup> depth;
    auto receivers = draws.groups;
    for (auto& group : receivers) {
        if (not participates(group)) {
            continue;
        }
        const auto transform = std::ranges::find(
            group.parameters, TransformParameters::blockName,
            &ShaderParameterBlock::name
        );
        if (transform == group.parameters.end() ||
            transform->bytes.size() != sizeof(TransformParameters)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Ambient depth requires a rigid transform"
            );
        }
        depth.push_back({
            .primitives = group.primitives,
            .shader = settings.depthShader,
            .parameters = {*transform},
        });
        group.shader = settings.receivers.at(group.shader);
    }
    return Draws{
        .depth = std::make_shared<const DrawGroupList>(std::move(depth)),
        .receivers =
            std::make_shared<const DrawGroupList>(std::move(receivers)),
        .parameters = std::move(*parameters),
    };
}

}  // namespace sl
