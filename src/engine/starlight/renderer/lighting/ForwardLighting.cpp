#include "ForwardLighting.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"
#include "starlight/renderer/lighting/PointShadowProjection.hh"

namespace sl {
namespace {

constexpr DepthState depthWrite{
    .compare = DepthCompare::less, .writeEnabled = true
};
constexpr std::string_view shadowViewBlock = "shadowView";
constexpr std::string_view shadowDepthBlock = "directionalShadowDepths";
constexpr std::string_view shadowViewsBlock = "directionalShadowViews";
using DirectionalViews =
    std::array<Mat4f, ForwardDirectionalLightParameters::capacity>;
using DirectionalDepths = std::array<
    FrameDepthTextureIndex, ForwardDirectionalLightParameters::capacity>;
using PointDepths =
    std::array<FrameDepthTextureIndex, ForwardPointLightParameters::capacity>;
constexpr std::string_view pointShadowDepthBlock = "pointShadowDepths";

bool hasUniform(
    const ShaderDescription& shader, std::string_view name, u64 size
) {
    const auto uniform =
        std::ranges::find(shader.uniforms, name, &ShaderUniform::name);
    return uniform != shader.uniforms.end() && uniform->size == size;
}

bool hasResourceArray(
    const ShaderDescription& shader, ShaderResourceKind kind
) {
    return std::ranges::any_of(
        shader.resourceTables, [kind](const ShaderResourceTable& table) {
            return std::ranges::contains(
                table.arrays, kind, &ShaderResourceArray::kind
            );
        }
    );
}

bool hasDirectionalShadowBindings(const ShaderDescription& shader) {
    return hasUniform(shader, shadowViewsBlock, sizeof(DirectionalViews)) &&
           hasUniform(shader, shadowDepthBlock, sizeof(DirectionalDepths)) &&
           hasResourceArray(shader, ShaderResourceKind::depthTexture);
}

bool hasPointShadowBindings(const ShaderDescription& shader) {
    const bool pointBlocksMatch =
        hasUniform(shader, pointShadowDepthBlock, sizeof(PointDepths)) &&
        hasUniform(
            shader, PointShadowParameters::blockName,
            sizeof(PointShadowParameters)
        ) &&
        hasUniform(
            shader, ForwardPointLightParameters::blockName,
            sizeof(ForwardPointLightParameters)
        );
    return pointBlocksMatch &&
           hasResourceArray(shader, ShaderResourceKind::depthCube) &&
           hasResourceArray(shader, ShaderResourceKind::sampler);
}

struct ReceiverInputs {
    bool directional{false};
    bool point{false};
    bool cascades{false};
    bool singleMapOnly{false};
};

struct ShadowReceiver {
    ShaderHandle shader;
    ReceiverInputs inputs;
};

using ShadowReceivers = std::unordered_map<ShaderHandle, ShadowReceiver>;

Result<ShadowReceiver> reflectShadowReceiver(
    ShaderHandle handle, const ShaderDescription& shader
) {
    const auto declares = [&](std::string_view name) {
        return std::ranges::contains(
            shader.uniforms, name, &ShaderUniform::name
        );
    };
    const bool cascades =
        declares(DirectionalShadowCascadeParameters::blockName);
    const bool validCascades =
        not cascades ||
        hasUniform(
            shader, DirectionalShadowCascadeParameters::blockName,
            sizeof(DirectionalShadowCascadeParameters)
        );
    const bool directional =
        declares(shadowViewsBlock) || declares(shadowDepthBlock) || cascades;
    const bool point = declares(pointShadowDepthBlock) ||
                       declares(PointShadowParameters::blockName);
    const bool validDirectional =
        not directional ||
        (validCascades && hasDirectionalShadowBindings(shader));
    const bool validPoint = not point || hasPointShadowBindings(shader);
    const bool hasGraphicsStages =
        shader.entryPoints.contains(ShaderStage::vertex) &&
        shader.entryPoints.contains(ShaderStage::fragment);
    const bool hasShadowInputs = directional || point;
    if (not hasGraphicsStages || not hasShadowInputs || not validDirectional ||
        not validPoint) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid forward shadow receiver shader"
        );
    }
    return ShadowReceiver{
        .shader = handle,
        .inputs = {
            .directional = directional,
            .point = point,
            .cascades = cascades,
            .singleMapOnly = directional && not cascades,
        },
    };
}

bool hasConfiguredReceiver(
    const DrawGroup& group, const ForwardShadowSettings& shadows
) {
    const auto program = shadows.shaders.find(group.shader);
    return not group.primitives.empty() && program != shadows.shaders.end() &&
           program->second.receiver.has_value();
}

bool isRigidShadowCaster(
    const DrawGroup& group, const ForwardShadowSettings& shadows
) {
    const auto program = shadows.shaders.find(group.shader);
    return group.castsShadows && not group.primitives.empty() &&
           program != shadows.shaders.end() &&
           program->second.supportsRigidDepth;
}

bool hasShadowDrawCandidates(
    std::span<const DrawGroup> groups, const ForwardShadowSettings& shadows
) {
    const bool hasReceiver =
        std::ranges::any_of(groups, [&](const auto& group) {
            return hasConfiguredReceiver(group, shadows);
        });
    if (not hasReceiver) {
        return false;
    }

    const bool hasCaster = std::ranges::any_of(groups, [&](const auto& group) {
        return isRigidShadowCaster(group, shadows);
    });
    return hasCaster;
}

Result<std::vector<DrawGroup>> makeShadowCasters(
    std::span<const DrawGroup> groups, const ForwardShadowSettings& shadows
) {
    std::vector<DrawGroup> casters;
    for (const auto& group : groups) {
        if (not isRigidShadowCaster(group, shadows)) {
            continue;
        }

        const auto transform = std::ranges::find(
            group.parameters, TransformParameters::blockName,
            &ShaderParameterBlock::name
        );
        if (transform == group.parameters.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Shadow caster requires a transform block"
            );
        }
        casters.push_back({
            .primitives = group.primitives,
            .shader = shadows.rigidDepth,
            .parameters = {*transform},
        });
    }

    return casters;
}

PassPlan makeShadowPass(
    std::string_view label, PassDepth depth,
    const std::shared_ptr<const DrawGroupList>& casters,
    const ShaderParameterBlock& projection
) {
    return PassPlan{
        .description = {.label = Str{label}, .depthAttachment = depth},
        .parameters = {projection},
        .drawLists = {{.draws = casters, .depth = depthWrite}},
    };
}

struct PointShadows {
    std::vector<FrameDepthRead> reads;
    PointShadowParameters parameters;
};

Result<FrameDepthRead> appendPointShadow(
    ForwardLightingPlan& plan, u32 index, const PointLight& light,
    const ForwardPointShadowSettings& settings,
    const std::shared_ptr<const DrawGroupList>& casters
) {
    const bool validBias =
        std::isfinite(settings.receiverBias) && settings.receiverBias >= 0.0f;
    if (not validBias || not settings.sampler.valid()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid point shadow bias or sampler"
        );
    }

    const DepthTextureDescription texture{
        .width = settings.resolution,
        .height = settings.resolution,
        .shape = TextureShape::cube,
    };
    if (const auto r = texture.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const auto projection =
        PointShadowProjection::make(light, settings.nearPlane);
    if (not projection) {
        return Error::unexpected(projection.error());
    }

    const FrameDepthId id{plan.depthTextures.size()};
    plan.depthTextures.push_back(texture);

    for (const auto& face : *projection) {
        const PassDepth depth{.target = CubeFaceDepth{id, face.face}};
        const auto view = ShaderParameterBlock::fromValue(
            Str{shadowViewBlock}, face.worldToClip
        );
        plan.sharedShadowPasses.push_back(
            makeShadowPass("Point Shadow Face", depth, casters, view)
        );
    }
    return FrameDepthRead{
        id, Str{pointShadowDepthBlock}, TextureShape::cube,
        DepthArrayElement{index, ForwardPointLightParameters::capacity}
    };
}

Result<void> validateRigidShadowShader(
    ShaderHandle handle, const RenderPath::ShaderLookup& lookupShader
) {
    const auto* caster = lookupShader(handle);
    const bool validCaster =
        caster && caster->entryPoints.size() == 1 &&
        caster->entryPoints.contains(ShaderStage::vertex) &&
        caster->uniforms.size() == 2 && caster->resourceTables.empty() &&
        hasUniform(
            *caster, TransformParameters::blockName, sizeof(TransformParameters)
        ) &&
        hasUniform(*caster, shadowViewBlock, sizeof(Mat4f));
    if (not validCaster) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid rigid shadow depth shader"
        );
    }
    return {};
}

Result<ShadowReceivers> resolveShadowReceivers(
    const ForwardShadowSettings& shadows,
    const RenderPath::ShaderLookup& lookupShader
) {
    if (not lookupShader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing shadow shader lookup"
        );
    }
    ShadowReceivers receivers;
    for (const auto& [color, roles] : shadows.shaders) {
        if (not lookupShader(color)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unknown forward shadow color shader"
            );
        }
        if (not roles.receiver) {
            continue;
        }
        const auto receiver = *roles.receiver;
        const auto* shader = lookupShader(receiver);
        if (receiver == color || not shader) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid forward shadow receiver shader"
            );
        }
        const auto reflected = reflectShadowReceiver(receiver, *shader);
        if (not reflected) {
            return Error::unexpected(reflected.error());
        }
        receivers.emplace(color, *reflected);
    }
    return receivers;
}

constexpr std::string_view environmentBlock = "specularEnvironment";

struct LightingBlocks {
    ForwardDirectionalLightParameters directional;
    ForwardLightingBlocks parameters;
};

Result<LightingBlocks> prepareLightBlocks(
    const RenderScene& scene, ForwardLightLimits limits,
    bool filterDirectionalShadows
) {
    const auto directional = ForwardDirectionalLightBlocks::fromLights(
        scene.directionalLights, limits.directional
    );
    if (not directional) {
        return Error::unexpected(directional.error());
    }
    const auto point =
        ForwardPointLightBlocks::fromLights(scene.pointLights, limits.point);
    if (not point) {
        return Error::unexpected(point.error());
    }
    const auto rect =
        ForwardRectLightParameters::fromLights(scene.rectLights, limits.rect);
    if (not rect) {
        return Error::unexpected(rect.error());
    }
    if (const auto r = scene.diffuseIrradiance.validate(); not r) {
        return Error::unexpected(r.error());
    }
    std::array<Vec4f, diffuseIrradianceCoefficientCount> irradiance;
    std::ranges::transform(
        scene.diffuseIrradiance.coefficients, irradiance.begin(),
        [](const Vec3f& value) { return Vec4f{value, 0.0f}; }
    );

    Vec4u environmentIndices{0};
    if (scene.specularEnvironment) {
        const auto& environment = *scene.specularEnvironment;
        if (not environment.texture.valid() ||
            not environment.sampler.valid()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid specular environment binding"
            );
        }
        environmentIndices = {
            environment.texture.id, environment.sampler.id, 1, 0
        };
    }

    const Vec4u lightCounts{
        u32(scene.directionalLights.size()),
        u32(scene.pointLights.size()),
        u32(filterDirectionalShadows),
        u32(scene.rectLights.size()),
    };
    return LightingBlocks{
        .directional = directional->parameters,
        .parameters = std::array{
            ShaderParameterBlock::fromValue(
                Str{ForwardDirectionalLightParameters::blockName},
                directional->parameters
            ),
            ShaderParameterBlock::fromValue(
                Str{ForwardPointLightParameters::blockName}, point->parameters
            ),
            ShaderParameterBlock::fromValue(
                Str{ForwardDirectionalColors::blockName}, directional->colors
            ),
            ShaderParameterBlock::fromValue(
                Str{ForwardSpotCones::blockName}, point->cones
            ),
            ShaderParameterBlock::fromValue("diffuseIrradiance", irradiance),
            ShaderParameterBlock::fromValue(
                Str{environmentBlock}, environmentIndices
            ),
            ShaderParameterBlock::fromValue("forwardLightCounts", lightCounts),
            ShaderParameterBlock::fromValue(
                Str{ForwardRectLightParameters::blockName}, *rect
            ),
        },
    };
}

bool hasCamera(const RenderView& view) { return view.camera.has_value(); }

const ShadowReceiver* findReceiver(
    const ShadowReceivers& receivers, const DrawGroup& group
) {
    const auto receiver = receivers.find(group.shader);
    if (group.primitives.empty() || receiver == receivers.end()) {
        return nullptr;
    }
    return &receiver->second;
}

ReceiverInputs availableReceiverInputs(
    std::span<const DrawGroup> groups, const ShadowReceivers& receivers
) {
    ReceiverInputs inputs;
    for (const auto& group : groups) {
        if (const auto* receiver = findReceiver(receivers, group)) {
            inputs.directional |= receiver->inputs.directional;
            inputs.singleMapOnly |= receiver->inputs.singleMapOnly;
            inputs.point |= receiver->inputs.point;
        }
    }
    return inputs;
}

ReceiverInputs selectShadowReceivers(
    std::vector<DrawGroup>& groups, const ShadowReceivers& receivers,
    const ShaderResourceDependencies& pointResources, bool hasDirectionalShadow,
    bool hasPointShadow
) {
    ReceiverInputs inputs;
    for (auto& group : groups) {
        const auto* receiver = findReceiver(receivers, group);
        if (not receiver) {
            continue;
        }
        const bool samplesDirectional =
            hasDirectionalShadow && receiver->inputs.directional;
        const bool samplesPoint = hasPointShadow && receiver->inputs.point;
        if (not samplesDirectional && not samplesPoint) {
            continue;
        }
        inputs.directional |= receiver->inputs.directional;
        inputs.point |= receiver->inputs.point;
        inputs.cascades |= receiver->inputs.cascades;
        if (samplesPoint) {
            group.sampledResources.mergeWith(pointResources);
        }
        group.shader = receiver->shader;
    }
    return inputs;
}

struct DirectionalMaps {
    DirectionalViews matrices{};
    DirectionalShadowCascadeParameters cascades{};

    void append(
        ForwardLightingPlan& plan, ForwardViewLighting& lighting,
        const DepthTextureDescription& texture,
        const std::shared_ptr<const DrawGroupList>& casters, u32 slot,
        const Mat4f& projection
    ) {
        const FrameDepthId id{plan.depthTextures.size()};
        plan.depthTextures.push_back(texture);
        matrices[slot] = projection;
        lighting.shadowPasses.push_back(makeShadowPass(
            "Directional Shadow Pass", PassDepth{.target = Depth2D{id}},
            casters,
            ShaderParameterBlock::fromValue(Str{shadowViewBlock}, projection)
        ));
        lighting.shadowReads.push_back(
            {id, Str{shadowDepthBlock}, TextureShape::texture2D,
             DepthArrayElement{
                 slot, ForwardDirectionalLightParameters::capacity
             }}
        );
    }
};

Result<void> appendDirectionalShadows(
    ForwardLightingPlan& plan, std::span<const RenderView> views,
    const ForwardDirectionalLightParameters& lights,
    std::span<const u32> indices, const ForwardShadowSettings& settings,
    const std::shared_ptr<const DrawGroupList>& casters
) {
    const DepthTextureDescription texture{
        .width = settings.resolution, .height = settings.resolution
    };
    if (const auto r = texture.validate(); not r) {
        return r;
    }

    constexpr auto count = DirectionalShadowCascades::count;
    if (settings.directionalCascadeSplits &&
        indices.size() > ForwardDirectionalLightParameters::capacity / count) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Too many directional shadow maps per view"
        );
    }

    for (auto [view, lighting] : std::views::zip(views, plan.views)) {
        if (not view.camera) {
            continue;
        }
        DirectionalMaps maps;
        const auto& camera = *view.camera;
        maps.cascades.viewDepth = -glm::transpose(camera.worldToView)[2];

        for (auto index : indices) {
            const Vec3f direction{lights.lights[index]};
            if (not settings.directionalCascadeSplits) {
                const auto projection = DirectionalShadowProjection::fit(
                    camera, direction, settings.coverage
                );
                if (not projection) {
                    return Error::unexpected(projection.error());
                }
                maps.cascades.lights[index] = {.first = index, .count = 1};
                maps.append(
                    plan, lighting, texture, casters, index, *projection
                );
                continue;
            }

            const auto slices = DirectionalShadowProjection::fitCascades(
                camera, direction, settings.coverage,
                *settings.directionalCascadeSplits, settings.resolution
            );
            if (not slices) {
                return Error::unexpected(slices.error());
            }
            const auto first = static_cast<u32>(lighting.shadowReads.size());
            maps.cascades.lights[index] = {.first = first, .count = count};
            maps.cascades.ends = Vec4f{slices->ends, 0.0f};
            maps.cascades.blendStarts = Vec4f{slices->blendStarts, 0.0f};
            for (u32 i = 0; i < count; ++i) {
                maps.append(
                    plan, lighting, texture, casters, first + i,
                    slices->matrices[i]
                );
            }
        }
        lighting.parameters.push_back(
            ShaderParameterBlock::fromValue(
                Str{shadowViewsBlock}, maps.matrices
            )
        );
        lighting.parameters.push_back(
            ShaderParameterBlock::fromValue(
                Str{DirectionalShadowCascadeParameters::blockName},
                maps.cascades
            )
        );
    }
    return {};
}

// Bind after receiver selection. Camera-less views may still use the
// original program while a camera view uses the shadow receiver.
struct OpaqueDraws {
    Opt<SpecularEnvironment> environment;
    const RenderPath::ShaderLookup& lookupShader;

    std::shared_ptr<const DrawGroupList> makeList(
        std::vector<DrawGroup> groups
    ) const {
        if (environment) {
            const auto resources = environment->resources();
            for (auto& group : groups) {
                const auto* shader = lookupShader(group.shader);
                if (shader &&
                    hasUniform(*shader, environmentBlock, sizeof(Vec4u))) {
                    group.sampledResources.mergeWith(resources);
                    group.textureRequirements.push_back(
                        {environment->texture, ShaderResourceKind::colorCube}
                    );
                }
            }
        }
        return std::make_shared<const DrawGroupList>(std::move(groups));
    }
};

void useDrawsForAllViews(
    ForwardLightingPlan& plan, std::vector<DrawGroup>&& groups,
    const OpaqueDraws& opaque
) {
    if (plan.views.empty()) {
        return;
    }
    const auto draws = opaque.makeList(std::move(groups));
    for (auto& view : plan.views) {
        view.draws = draws;
    }
}

void completeShadowInputs(
    ForwardLightingPlan& plan, std::vector<DrawGroup>&& groups,
    const ShadowReceivers& receivers, const PointShadows& points,
    bool hasDirectionalShadow, const OpaqueDraws& opaque
) {
    const auto hasDirectionalPass = [](const ForwardViewLighting& view) {
        return not view.shadowPasses.empty();
    };
    // Only camera-less views need the original shaders when the frame uses
    // directional shadows alone.
    std::shared_ptr<const DrawGroupList> ordinary;
    const bool needsOrdinaryDraws =
        points.reads.empty() &&
        not std::ranges::all_of(plan.views, hasDirectionalPass);
    if (needsOrdinaryDraws) {
        ordinary = opaque.makeList(groups);
    }

    const auto inputs = selectShadowReceivers(
        groups, receivers, plan.resources, hasDirectionalShadow,
        not points.reads.empty()
    );
    const auto shadowed = opaque.makeList(std::move(groups));
    for (auto& lighting : plan.views) {
        if (lighting.shadowPasses.empty() && points.reads.empty()) {
            lighting.draws = ordinary;
            continue;
        }
        lighting.draws = shadowed;
        if (lighting.shadowPasses.empty() && inputs.directional) {
            if (inputs.cascades) {
                lighting.parameters.push_back(
                    ShaderParameterBlock::fromValue(
                        Str{DirectionalShadowCascadeParameters::blockName},
                        DirectionalShadowCascadeParameters{}
                    )
                );
            }
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{shadowViewsBlock}, DirectionalViews{}
                )
            );
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{shadowDepthBlock}, DirectionalDepths{}
                )
            );
        }

        if (not inputs.point) {
            continue;
        }
        lighting.parameters.push_back(
            ShaderParameterBlock::fromValue(
                Str{PointShadowParameters::blockName}, points.parameters
            )
        );
        lighting.shadowReads.append_range(points.reads);
        if (points.reads.empty()) {
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{pointShadowDepthBlock}, PointDepths{}
                )
            );
        }
    }
}

}  // namespace

Result<ForwardLightingPlan> planForwardLighting(
    RenderScene&& scene, std::span<const RenderView> views,
    const ForwardLightingMode& mode, const RenderPath::PrepareContext& context
) {
    const auto& lookupShader = context.lookupShader;
    const auto* settings = std::get_if<ForwardShadowSettings>(&mode);
    const bool filterDirectionalShadows =
        settings && settings->filterDirectionalShadows;
    auto blocks =
        prepareLightBlocks(scene, context.limits, filterDirectionalShadows);
    if (not blocks) {
        return Error::unexpected(blocks.error());
    }

    ForwardLightingPlan plan{
        .parameters = std::move(blocks->parameters),
    };
    plan.views.resize(views.size());
    const OpaqueDraws opaque{scene.specularEnvironment, lookupShader};
    if (scene.specularEnvironment && not lookupShader &&
        not scene.drawGroups.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Missing specular environment shader lookup"
        );
    }

    if (not settings) {
        useDrawsForAllViews(plan, std::move(scene.drawGroups), opaque);
        return plan;
    }

    // Keep source indices stable so a skipped light leaves its own slot
    // unavailable.
    std::vector<u32> directional;
    std::vector<u32> points;
    if (std::ranges::any_of(views, hasCamera)) {
        for (u32 i = 0; i < scene.directionalLights.size() &&
                        directional.size() < context.limits.directionalShadows;
             ++i) {
            if (scene.directionalLights[i]->intensity > 0) {
                directional.push_back(i);
            }
        }
    }
    if (settings->point && not views.empty()) {
        for (u32 i = 0; i < scene.pointLights.size() &&
                        points.size() < context.limits.pointShadows;
             ++i) {
            const auto& light = scene.pointLights[i];
            if (light.castsShadows && light.intensity > 0) {
                points.push_back(i);
            }
        }
    }
    const bool wantsDirectionalShadow = not directional.empty();
    const bool wantsPointShadow = not points.empty();
    const bool needsShadows =
        (wantsDirectionalShadow || wantsPointShadow) &&
        hasShadowDrawCandidates(scene.drawGroups, *settings);
    if (not needsShadows) {
        useDrawsForAllViews(plan, std::move(scene.drawGroups), opaque);
        return plan;
    }

    const auto receivers = resolveShadowReceivers(*settings, lookupShader);
    if (not receivers) {
        return Error::unexpected(receivers.error());
    }
    const auto available =
        availableReceiverInputs(scene.drawGroups, *receivers);
    const bool fitDirectionalShadows =
        wantsDirectionalShadow && available.directional;
    const bool needsCascades =
        fitDirectionalShadows && settings->directionalCascadeSplits;
    if (needsCascades && available.singleMapOnly) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Directional shadow receiver lacks directionalShadowCascades"
        );
    }
    const bool renderPointShadow = wantsPointShadow && available.point;
    if (not fitDirectionalShadows && not renderPointShadow) {
        useDrawsForAllViews(plan, std::move(scene.drawGroups), opaque);
        return plan;
    }

    const auto r =
        validateRigidShadowShader(settings->rigidDepth, lookupShader);
    if (not r) {
        return Error::unexpected(r.error());
    }
    auto casters = makeShadowCasters(scene.drawGroups, *settings);
    if (not casters) {
        return Error::unexpected(casters.error());
    }
    const auto casterDraws =
        std::make_shared<const DrawGroupList>(std::move(*casters));

    PointShadows shadows;
    if (renderPointShadow) {
        plan.resources.samplers.push_back(settings->point->sampler);
        shadows.parameters = {
            .nearPlane = settings->point->nearPlane,
            .receiverBias = settings->point->receiverBias,
            .samplerIndex = settings->point->sampler.id
        };
        plan.sharedShadowPasses.reserve(points.size() * cubeFaceCount);
        for (auto index : points) {
            auto shadow = appendPointShadow(
                plan, index, scene.pointLights[index], *settings->point,
                casterDraws
            );
            if (not shadow) {
                return Error::unexpected(shadow.error());
            }
            shadows.reads.push_back(std::move(*shadow));
        }
    }
    if (fitDirectionalShadows) {
        const auto result = appendDirectionalShadows(
            plan, views, blocks->directional, directional, *settings,
            casterDraws
        );
        if (not result) {
            return Error::unexpected(result.error());
        }
    }

    completeShadowInputs(
        plan, std::move(scene.drawGroups), *receivers, shadows,
        fitDirectionalShadows, opaque
    );
    return plan;
}

}  // namespace sl
