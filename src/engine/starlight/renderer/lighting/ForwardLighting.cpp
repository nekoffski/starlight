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

struct ShadowReceiver {
    ShaderHandle shader;
    bool directional;
    bool point;
};

struct ShadowModes {
    bool directional{false};
    bool point{false};

    bool any() const { return directional || point; }

    bool uses(const ShadowReceiver& receiver) const {
        return (directional && receiver.directional) ||
               (point && receiver.point);
    }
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
        .shader = handle, .directional = directional, .point = point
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

struct PointShadowPlan {
    DepthTextureDescription texture;
    std::vector<PassPlan> passes;
    PointShadowParameters parameters;
};

Result<PointShadowPlan> makePointShadow(
    const PointLight& light, const ForwardPointShadowSettings& settings,
    ForwardDrawRange casters, FrameDepthId id
) {
    const bool validBias =
        std::isfinite(settings.receiverBias) && settings.receiverBias >= 0.0f;
    if (not validBias || not settings.sampler.valid()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid point shadow bias or sampler"
        );
    }

    PointShadowPlan shadow{
        .texture =
            {.width = settings.resolution,
             .height = settings.resolution,
             .shape = TextureShape::cube},
        .parameters = {
            .nearPlane = settings.nearPlane,
            .receiverBias = settings.receiverBias,
            .samplerIndex = settings.sampler.id,
        },
    };
    if (const auto r = shadow.texture.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const auto projection =
        PointShadowProjection::make(light, settings.nearPlane);
    if (not projection) {
        return Error::unexpected(projection.error());
    }

    shadow.passes.reserve(projection->size());
    for (const auto& face : *projection) {
        const PassDepth depth{.target = CubeFaceDepth{id, face.face}};
        const auto view = ShaderParameterBlock::fromValue(
            Str{shadowViewBlock}, face.worldToClip
        );
        shadow.passes.push_back(
            makeShadowPass("Point Shadow Face", depth, casters, view)
        );
    }
    return shadow;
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
    ForwardLightingParameters directional;
    std::array<ShaderParameterBlock, 3> parameters;
};

Result<LightingBlocks> prepareLightBlocks(const RenderScene& scene) {
    const auto directional =
        ForwardLightingParameters::fromLights(scene.directionalLights);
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
                Str{ForwardLightingParameters::blockName}, *directional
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

ShadowModes activeShadowModes(
    ShadowModes requested, std::span<const RenderItem> items,
    const ShadowReceivers& receivers
) {
    ShadowModes active;
    for (const auto& item : items) {
        if (const auto* receiver = findReceiver(receivers, item)) {
            active.directional |=
                requested.directional && receiver->directional;
            active.point |= requested.point && receiver->point;
        }
    }
    return active;
}

ShadowModes selectShadowReceiverShaders(
    std::span<RenderItem> items, const ShadowReceivers& receivers,
    ShadowModes active, const ShaderResourceDependencies& resources
) {
    ShadowModes receiverInputs;
    for (auto& item : items) {
        const auto* receiver = findReceiver(receivers, item);
        if (not receiver || not active.uses(*receiver)) {
            continue;
        }
        receiverInputs.directional |= receiver->directional;
        receiverInputs.point |= receiver->point;
        if (active.point && receiver->point) {
            item.sampledResources.mergeWith(resources);
        }
        item.shader = receiver->shader;
    }
    return receiverInputs;
}

struct ShadowDraws {
    std::vector<RenderItem> items;
    ShaderResourceDependencies resources;
    ForwardDrawRange ordinary;
    ForwardDrawRange shadowed;
    ForwardDrawRange casters;
    ShadowModes active;
    // A selected shader can require bindings for an inactive shadow mode.
    ShadowModes receiverInputs;
};

Result<ShadowDraws> prepareShadowDraws(
    std::vector<RenderItem>&& items, ShadowModes requested,
    std::span<const RenderView> views, const ForwardShadowSettings& settings,
    const RenderPath::ShaderLookup& lookupShader
) {
    ShadowDraws draws{.items = std::move(items)};
    draws.ordinary = {.count = draws.items.size()};
    if (not requested.any() ||
        not hasShadowDrawCandidates(draws.items, settings)) {
        return draws;
    }

    const auto receivers = resolveShadowReceivers(settings, lookupShader);
    if (not receivers) {
        return Error::unexpected(receivers.error());
    }
    draws.active = activeShadowModes(requested, draws.items, *receivers);
    if (not draws.active.any()) {
        return draws;
    }

    const auto r = validateRigidShadowShader(settings.rigidDepth, lookupShader);
    if (not r) {
        return Error::unexpected(r.error());
    }
    auto casters = makeShadowCasters(draws.items, settings);
    if (not casters) {
        return Error::unexpected(casters.error());
    }

    const bool keepOrdinaryDraws =
        not draws.active.point && not std::ranges::all_of(views, hasCamera);
    draws.shadowed = draws.ordinary;
    draws.items.reserve(
        draws.ordinary.count + casters->size() +
        (keepOrdinaryDraws ? draws.ordinary.count : 0)
    );
    if (keepOrdinaryDraws) {
        auto colorItems = draws.items;
        draws.shadowed.first = draws.ordinary.count;
        draws.items.append_range(std::views::as_rvalue(colorItems));
    }

    if (draws.active.point) {
        draws.resources.samplers.push_back(settings.point->sampler);
    }
    const auto colorItems =
        std::span(draws.items)
            .subspan(draws.shadowed.first, draws.shadowed.count);
    draws.receiverInputs = selectShadowReceiverShaders(
        colorItems, *receivers, draws.active, draws.resources
    );

    draws.casters = {.first = draws.items.size(), .count = casters->size()};
    draws.items.append_range(std::views::as_rvalue(*casters));
    return draws;
}

struct DirectionalShadowPlan {
    DepthTextureDescription texture;
    ShaderParameterBlock view;
    PassPlan pass;
};

Result<DirectionalShadowPlan> makeDirectionalShadow(
    const CameraMatrices& camera, const Vec3f& directionTo,
    const ForwardShadowSettings& settings, ForwardDrawRange casters,
    FrameDepthId id
) {
    const auto projection = DirectionalShadowProjection::fit(
        camera, directionTo, settings.coverage
    );
    if (not projection) {
        return Error::unexpected(projection.error());
    }

    const DepthTextureDescription texture{
        .width = settings.resolution,
        .height = settings.resolution,
    };
    if (const auto r = texture.validate(); not r) {
        return Error::unexpected(r.error());
    }

    auto shadowView =
        ShaderParameterBlock::fromValue(Str{shadowViewBlock}, *projection);
    auto pass = makeShadowPass(
        "Directional Shadow Pass", PassDepth{.target = Depth2D{id}}, casters,
        shadowView
    );
    return DirectionalShadowPlan{
        .texture = texture,
        .view = std::move(shadowView),
        .pass = std::move(pass)
    };
}

struct PointShadowBinding {
    FrameDepthId depth;
    PointShadowParameters parameters;
};

struct ShadowViewInputs {
    std::span<const RenderView> views;
    const ShadowDraws& draws;
    const ForwardShadowSettings& settings;
    const Vec3f& directionToLight;
    const PointShadowBinding& pointShadow;
};

Result<ForwardLightingPlan> prepareShadowViews(
    ForwardLightingPlan&& plan, const ShadowViewInputs& inputs
) {
    const auto& draws = inputs.draws;
    const auto& point = inputs.pointShadow;
    plan.views.reserve(inputs.views.size());
    for (const auto& view : inputs.views) {
        const bool directional = draws.active.directional && view.camera;
        const bool shadowed = directional || draws.active.point;
        ForwardViewLighting lighting{
            .draws = shadowed ? draws.shadowed : draws.ordinary
        };
        if (directional) {
            const FrameDepthId id{plan.depthTextures.size()};
            auto shadow = makeDirectionalShadow(
                *view.camera, inputs.directionToLight, inputs.settings,
                draws.casters, id
            );
            if (not shadow) {
                return Error::unexpected(shadow.error());
            }
            plan.depthTextures.push_back(shadow->texture);
            lighting.shadowPass = std::move(shadow->pass);
            lighting.parameters.push_back(std::move(shadow->view));
            lighting.shadowReads.push_back({id, Str{shadowDepthBlock}});
        } else if (shadowed && draws.receiverInputs.directional) {
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{shadowViewBlock}, Mat4f{1.0f}
                )
            );
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{shadowDepthBlock}, FrameDepthTextureIndex{}
                )
            );
        }

        if (shadowed && draws.receiverInputs.point) {
            lighting.parameters.push_back(
                ShaderParameterBlock::fromValue(
                    Str{PointShadowParameters::blockName}, point.parameters
                )
            );
            if (not draws.active.point) {
                lighting.parameters.push_back(
                    ShaderParameterBlock::fromValue(
                        Str{pointShadowDepthBlock}, FrameDepthTextureIndex{}
                    )
                );
            }
        }
        if (draws.active.point) {
            lighting.shadowReads.push_back(
                {point.depth, Str{pointShadowDepthBlock}, TextureShape::cube}
            );
        }
        plan.views.push_back(std::move(lighting));
    }
    return std::move(plan);
}

ShadowModes requestedShadows(
    const ForwardShadowSettings& settings, std::span<const RenderView> views,
    const ForwardLightingParameters& directional,
    std::span<const PointLight> points
) {
    return {
        .directional = directional.intensity > 0.0f &&
                       std::ranges::any_of(views, hasCamera),
        .point = settings.point && not views.empty() && not points.empty() &&
                 points.front().castsShadows && points.front().intensity > 0.0f,
    };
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

    ForwardLightingPlan plan{.parameters = std::move(blocks->parameters)};
    const auto* settings = std::get_if<ForwardShadowSettings>(&mode);
    if (not settings) {
        plan.items = std::move(scene.items);
        plan.views.resize(
            views.size(), {.draws = {.count = plan.items.size()}}
        );
        return plan;
    }

    const auto requested = requestedShadows(
        *settings, views, blocks->directional, scene.pointLights
    );
    auto draws = prepareShadowDraws(
        std::move(scene.items), requested, views, *settings, lookupShader
    );
    if (not draws) {
        return Error::unexpected(draws.error());
    }
    plan.items = std::move(draws->items);
    plan.resources = std::move(draws->resources);

    PointShadowBinding point{.depth = {plan.depthTextures.size()}};
    if (draws->active.point) {
        auto shadow = makePointShadow(
            scene.pointLights.front(), *settings->point, draws->casters,
            point.depth
        );
        if (not shadow) {
            return Error::unexpected(shadow.error());
        }
        plan.depthTextures.push_back(shadow->texture);
        plan.sharedShadowPasses = std::move(shadow->passes);
        point.parameters = shadow->parameters;
    }

    const ShadowViewInputs inputs{
        .views = views,
        .draws = *draws,
        .settings = *settings,
        .directionToLight = blocks->directional.directionTo,
        .pointShadow = point,
    };
    return prepareShadowViews(std::move(plan), inputs);
}

}  // namespace sl
