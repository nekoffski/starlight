#include "ForwardLighting.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frontend/FrameTextureParameters.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"
#include "starlight/renderer/lighting/PointShadowProjection.hh"

namespace sl {
namespace {

constexpr DepthState depthWrite{
    .compare = DepthCompare::less, .writeEnabled = true
};
constexpr std::string_view shadowViewBlock = "shadowView";
constexpr std::string_view shadowDepthBlock = "shadowDepth";
constexpr std::string_view pointShadowDepthBlock = "pointShadowDepth";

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
    return hasUniform(shader, shadowViewBlock, sizeof(Mat4f)) &&
           hasUniform(
               shader, shadowDepthBlock, sizeof(FrameDepthTextureIndex)
           ) &&
           hasResourceArray(shader, ShaderResourceKind::depthTexture);
}

bool hasPointShadowBindings(const ShaderDescription& shader) {
    const bool pointBlocksMatch =
        hasUniform(
            shader, pointShadowDepthBlock, sizeof(FrameDepthTextureIndex)
        ) &&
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
    const bool directional =
        declares(shadowViewBlock) || declares(shadowDepthBlock);
    const bool point = declares(pointShadowDepthBlock) ||
                       declares(PointShadowParameters::blockName);
    const bool validDirectional =
        not directional || hasDirectionalShadowBindings(shader);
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
        .inputs = {.directional = directional, .point = point},
    };
}

bool hasConfiguredReceiver(
    const RenderItem& item, const ForwardShadowSettings& shadows
) {
    const auto program = shadows.shaders.find(item.shader);
    return not item.primitives.empty() && program != shadows.shaders.end() &&
           program->second.receiver.has_value();
}

bool isRigidShadowCaster(
    const RenderItem& item, const ForwardShadowSettings& shadows
) {
    const auto program = shadows.shaders.find(item.shader);
    return item.castsShadows && not item.primitives.empty() &&
           program != shadows.shaders.end() &&
           program->second.supportsRigidDepth;
}

bool hasShadowDrawCandidates(
    std::span<const RenderItem> items, const ForwardShadowSettings& shadows
) {
    const bool hasReceiver = std::ranges::any_of(items, [&](const auto& item) {
        return hasConfiguredReceiver(item, shadows);
    });
    if (not hasReceiver) {
        return false;
    }

    const bool hasCaster = std::ranges::any_of(items, [&](const auto& item) {
        return isRigidShadowCaster(item, shadows);
    });
    return hasCaster;
}

Result<std::vector<RenderItem>> makeShadowCasters(
    std::span<const RenderItem> items, const ForwardShadowSettings& shadows
) {
    std::vector<RenderItem> casters;
    for (const auto& item : items) {
        if (not isRigidShadowCaster(item, shadows)) {
            continue;
        }

        const auto transform = std::ranges::find(
            item.parameters, TransformParameters::blockName,
            &ShaderParameterBlock::name
        );
        if (transform == item.parameters.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Shadow caster requires a transform block"
            );
        }
        casters.push_back({
            .primitives = item.primitives,
            .shader = shadows.rigidDepth,
            .parameters = {*transform},
        });
    }

    return casters;
}

PassPlan makeShadowPass(
    std::string_view label, PassDepth depth, ForwardDrawRange casters,
    const ShaderParameterBlock& projection
) {
    return PassPlan{
        .description = {.label = Str{label}, .depthAttachment = depth},
        .parameters = {projection},
        .batches = {{
            .firstItem = casters.first,
            .itemCount = casters.count,
            .depth = depthWrite,
        }},
    };
}

/// Describes the cube read and shader inputs after its six writers are
/// scheduled.
struct PointShadowBinding {
    FrameDepthId depth;
    PointShadowParameters parameters;
};

Result<PointShadowBinding> appendPointShadow(
    ForwardLightingPlan& plan, const PointLight& light,
    const ForwardPointShadowSettings& settings, ForwardDrawRange casters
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
    plan.resources.samplers.push_back(settings.sampler);
    plan.sharedShadowPasses.reserve(projection->size());
    for (const auto& face : *projection) {
        const PassDepth depth{.target = CubeFaceDepth{id, face.face}};
        const auto view = ShaderParameterBlock::fromValue(
            Str{shadowViewBlock}, face.worldToClip
        );
        plan.sharedShadowPasses.push_back(
            makeShadowPass("Point Shadow Face", depth, casters, view)
        );
    }
    return PointShadowBinding{
        .depth = id,
        .parameters = {
            .nearPlane = settings.nearPlane,
            .receiverBias = settings.receiverBias,
            .samplerIndex = settings.sampler.id,
        },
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

struct LightingBlocks {
    ForwardDirectionalLightParameters directional;
    std::array<ShaderParameterBlock, 3> parameters;
};

Result<LightingBlocks> prepareLightBlocks(const RenderScene& scene) {
    const auto directional =
        ForwardDirectionalLightParameters::fromLights(scene.directionalLights);
    if (not directional) {
        return Error::unexpected(directional.error());
    }
    const auto point =
        ForwardPointLightParameters::fromLights(scene.pointLights);
    if (not point) {
        return Error::unexpected(point.error());
    }
    if (const auto r = scene.diffuseIrradiance.validate(); not r) {
        return Error::unexpected(r.error());
    }
    std::array<Vec4f, diffuseIrradianceCoefficientCount> irradiance;
    std::ranges::transform(
        scene.diffuseIrradiance.coefficients, irradiance.begin(),
        [](const Vec3f& value) { return Vec4f{value, 0.0f}; }
    );

    return LightingBlocks{
        .directional = *directional,
        .parameters = {
            ShaderParameterBlock::fromValue(
                Str{ForwardDirectionalLightParameters::blockName}, *directional
            ),
            ShaderParameterBlock::fromValue(
                Str{ForwardPointLightParameters::blockName}, *point
            ),
            ShaderParameterBlock::fromValue("diffuseIrradiance", irradiance),
        },
    };
}

bool hasCamera(const RenderView& view) { return view.camera.has_value(); }

const ShadowReceiver* findReceiver(
    const ShadowReceivers& receivers, const RenderItem& item
) {
    const auto receiver = receivers.find(item.shader);
    if (item.primitives.empty() || receiver == receivers.end()) {
        return nullptr;
    }
    return &receiver->second;
}

ReceiverInputs availableReceiverInputs(
    std::span<const RenderItem> items, const ShadowReceivers& receivers
) {
    ReceiverInputs inputs;
    for (const auto& item : items) {
        if (const auto* receiver = findReceiver(receivers, item)) {
            inputs.directional |= receiver->inputs.directional;
            inputs.point |= receiver->inputs.point;
        }
    }
    return inputs;
}

/// A shared color draw range for views with shadows. Its input flags describe
/// the selected shaders' requirements, including disabled inputs they need.
struct ShadowReceiverDraws {
    ForwardDrawRange range;
    ReceiverInputs inputs;
};

ShadowReceiverDraws prepareShadowDraws(
    ForwardLightingPlan& plan, ForwardDrawRange ordinary,
    const ShadowReceivers& receivers, bool hasPointShadow
) {
    const auto writesDirectional = [](const ForwardViewLighting& view) {
        return view.shadowPass.has_value();
    };
    const bool hasDirectionalShadow =
        std::ranges::any_of(plan.views, writesDirectional);
    const bool keepOrdinaryDraws =
        not hasPointShadow &&
        not std::ranges::all_of(plan.views, writesDirectional);
    ShadowReceiverDraws draws{.range = ordinary};
    if (keepOrdinaryDraws) {
        const auto colorItems =
            std::span(plan.items).subspan(ordinary.first, ordinary.count);
        std::vector<RenderItem> shadowItems(
            colorItems.begin(), colorItems.end()
        );
        draws.range.first = plan.items.size();
        plan.items.append_range(std::views::as_rvalue(shadowItems));
    }

    auto colorItems =
        std::span(plan.items).subspan(draws.range.first, draws.range.count);
    for (auto& item : colorItems) {
        const auto* receiver = findReceiver(receivers, item);
        if (not receiver) {
            continue;
        }
        const bool samplesDirectional =
            hasDirectionalShadow && receiver->inputs.directional;
        const bool samplesPoint = hasPointShadow && receiver->inputs.point;
        if (not samplesDirectional && not samplesPoint) {
            continue;
        }
        draws.inputs.directional |= receiver->inputs.directional;
        draws.inputs.point |= receiver->inputs.point;
        if (samplesPoint) {
            item.sampledResources.mergeWith(plan.resources);
        }
        item.shader = receiver->shader;
    }
    return draws;
}

Result<void> appendDirectionalShadows(
    ForwardLightingPlan& plan, std::span<const RenderView> views,
    const Vec3f& directionTo, const ForwardShadowSettings& settings,
    ForwardDrawRange casters
) {
    const DepthTextureDescription texture{
        .width = settings.resolution,
        .height = settings.resolution,
    };
    for (const auto& [view, lighting] : std::views::zip(views, plan.views)) {
        if (not view.camera) {
            continue;
        }
        const auto projection = DirectionalShadowProjection::fit(
            *view.camera, directionTo, settings.coverage
        );
        if (not projection) {
            return Error::unexpected(projection.error());
        }
        if (const auto r = texture.validate(); not r) {
            return r;
        }
        const FrameDepthId id{plan.depthTextures.size()};
        plan.depthTextures.push_back(texture);
        auto shadowView =
            ShaderParameterBlock::fromValue(Str{shadowViewBlock}, *projection);
        lighting.shadowPass = makeShadowPass(
            "Directional Shadow Pass", PassDepth{.target = Depth2D{id}},
            casters, shadowView
        );
        lighting.parameters.push_back(std::move(shadowView));
        lighting.shadowReads.push_back({id, Str{shadowDepthBlock}});
    }
    return {};
}

void completeShadowInputs(
    ForwardLightingPlan& plan, const ShadowReceiverDraws& draws,
    const Opt<PointShadowBinding>& point
) {
    for (auto& lighting : plan.views) {
        if (not lighting.shadowPass && not point) {
            continue;
        }
        lighting.draws = draws.range;
        if (not lighting.shadowPass && draws.inputs.directional) {
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{shadowViewBlock}, Mat4f{1.0f}
                )
            );
            lighting.parameters.push_back(
                depthTextureParameter(shadowDepthBlock)
            );
        }

        if (not draws.inputs.point) {
            continue;
        }
        const auto pointParameters =
            point ? point->parameters : PointShadowParameters{};
        lighting.parameters.push_back(
            ShaderParameterBlock::fromValue(
                Str{PointShadowParameters::blockName}, pointParameters
            )
        );
        if (point) {
            lighting.shadowReads.push_back(
                {point->depth, Str{pointShadowDepthBlock}, TextureShape::cube}
            );
        } else {
            lighting.parameters.push_back(
                depthTextureParameter(pointShadowDepthBlock)
            );
        }
    }
}

}  // namespace

Result<ForwardLightingPlan> planForwardLighting(
    RenderScene&& scene, std::span<const RenderView> views,
    const ForwardLightingMode& mode,
    const RenderPath::ShaderLookup& lookupShader
) {
    auto blocks = prepareLightBlocks(scene);
    if (not blocks) {
        return Error::unexpected(blocks.error());
    }

    ForwardLightingPlan plan{
        .items = std::move(scene.items),
        .parameters = std::move(blocks->parameters),
    };
    const ForwardDrawRange ordinary{.count = plan.items.size()};
    plan.views.resize(views.size(), {.draws = ordinary});

    const auto* settings = std::get_if<ForwardShadowSettings>(&mode);
    if (not settings) {
        return plan;
    }

    const bool wantsDirectionalShadow = blocks->directional.intensity > 0.0f &&
                                        std::ranges::any_of(views, hasCamera);
    const bool wantsPointShadow = settings->point && not views.empty() &&
                                  not scene.pointLights.empty() &&
                                  scene.pointLights.front().castsShadows &&
                                  scene.pointLights.front().intensity > 0.0f;
    if ((not wantsDirectionalShadow && not wantsPointShadow) ||
        not hasShadowDrawCandidates(plan.items, *settings)) {
        return plan;
    }

    const auto receivers = resolveShadowReceivers(*settings, lookupShader);
    if (not receivers) {
        return Error::unexpected(receivers.error());
    }
    const auto available = availableReceiverInputs(plan.items, *receivers);
    const bool fitDirectionalShadows =
        wantsDirectionalShadow && available.directional;
    const bool renderPointShadow = wantsPointShadow && available.point;
    if (not fitDirectionalShadows && not renderPointShadow) {
        return plan;
    }

    const auto r =
        validateRigidShadowShader(settings->rigidDepth, lookupShader);
    if (not r) {
        return Error::unexpected(r.error());
    }
    auto casters = makeShadowCasters(plan.items, *settings);
    if (not casters) {
        return Error::unexpected(casters.error());
    }
    const ForwardDrawRange casterRange{
        .first = plan.items.size(), .count = casters->size()
    };
    plan.items.append_range(std::views::as_rvalue(*casters));

    Opt<PointShadowBinding> point;
    if (renderPointShadow) {
        const auto shadow = appendPointShadow(
            plan, scene.pointLights.front(), *settings->point, casterRange
        );
        if (not shadow) {
            return Error::unexpected(shadow.error());
        }
        point = *shadow;
    }
    if (fitDirectionalShadows) {
        const auto directional = appendDirectionalShadows(
            plan, views, blocks->directional.directionTo, *settings, casterRange
        );
        if (not directional) {
            return Error::unexpected(directional.error());
        }
    }

    const auto draws =
        prepareShadowDraws(plan, ordinary, *receivers, point.has_value());
    completeShadowInputs(plan, draws, point);
    return plan;
}

}  // namespace sl
