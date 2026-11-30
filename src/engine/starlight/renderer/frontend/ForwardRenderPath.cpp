#include "ForwardRenderPath.hh"

#include <algorithm>
#include <array>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"

namespace sl {
namespace {

constexpr DepthState depthWrite{
    .compare = DepthCompare::less, .writeEnabled = true
};
constexpr std::string_view shadowViewBlock = "shadowView";
constexpr std::string_view shadowDepthBlock = "shadowDepth";
constexpr std::string_view pointShadowDepthBlock = "pointShadowDepth";

struct DrawRange {
    u64 first;
    u64 count;
};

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

struct ShadowReceiver {
    ShaderHandle shader;
    bool directional;
    bool point;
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
        not directional ||
        (hasUniform(shader, shadowViewBlock, sizeof(Mat4f)) &&
         hasUniform(shader, shadowDepthBlock, sizeof(FrameDepthTextureIndex)) &&
         hasResourceArray(shader, ShaderResourceKind::depthTexture));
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
    const bool pointTablesMatch =
        hasResourceArray(shader, ShaderResourceKind::depthCube) &&
        hasResourceArray(shader, ShaderResourceKind::sampler);
    const bool validPoint = not point || (pointBlocksMatch && pointTablesMatch);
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

Result<PreparedPass> makeOpaquePass(
    RenderView&& view, const Vec4f& clearColor,
    std::span<const ShaderParameterBlock> lighting, DrawRange draws
) {
    if (view.camera) {
        const auto& camera = *view.camera;
        const bool validCamera =
            isFinite(camera.worldToView) && isFinite(camera.viewToClip);
        if (not validCamera) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid camera matrices"
            );
        }
        view.parameters.push_back(
            ShaderParameterBlock::fromValue("view", camera)
        );
    }
    view.parameters.append_range(lighting);

    RenderGraphPassDescription description{
        .label = "Opaque Pass",
        .colorAttachments = {{
            .target = view.target,
            .loadOp = LoadOp::clear,
            .storeOp = StoreOp::store,
            .clearColor = clearColor,
        }},
        .depthAttachment = DepthAttachment{},
        .unavailableSurface = UnavailableSurfacePolicy::skipPass,
    };
    return PreparedPass{
        .description = std::move(description),
        .depth = depthWrite,
        .parameters = std::move(view.parameters),
        .firstItem = draws.first,
        .itemCount = draws.count,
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
    return hasReceiver && std::ranges::any_of(items, [&](const auto& item) {
               return isRigidShadowCaster(item, shadows);
           });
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

PreparedPass makeShadowPass(
    const FrameDepthOutput& output, DrawRange casters,
    const ShaderParameterBlock& projection
) {
    return PreparedPass{
        .description =
            {.label = "Directional Shadow Pass", .frameDepthOutput = output},
        .depth = depthWrite,
        .parameters = {projection},
        .firstItem = casters.first,
        .itemCount = casters.count,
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
        if (const auto receiver = roles.receiver; receiver) {
            const auto* shader = lookupShader(*receiver);
            if (*receiver == color || not shader) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Invalid forward shadow receiver shader"
                );
            }
            const auto reflected = reflectShadowReceiver(*receiver, *shader);
            if (not reflected) {
                return Error::unexpected(reflected.error());
            }
            receivers.emplace(color, *reflected);
        }
    }
    return receivers;
}

}  // namespace

ForwardRenderPath::ForwardRenderPath(const ForwardShadowSettings& shadows)
    : m_shadows(shadows) {}

Result<PreparedFrame> ForwardRenderPath::prepare(
    RenderRequest request, const ShaderLookup& lookupShader
) const {
    const auto light =
        ForwardLightingParameters::fromLights(request.scene.directionalLights);
    if (not light) {
        return Error::unexpected(light.error());
    }
    const auto pointLight =
        ForwardPointLightParameters::fromLights(request.scene.pointLights);
    if (not pointLight) {
        return Error::unexpected(pointLight.error());
    }

    const std::array lighting{
        ShaderParameterBlock::fromValue(
            Str{ForwardLightingParameters::blockName}, *light
        ),
        ShaderParameterBlock::fromValue(
            Str{ForwardPointLightParameters::blockName}, *pointLight
        ),
    };

    PreparedFrame frame{
        .items = std::move(request.scene.items),
        .resources = std::move(request.resources),
    };
    frame.passes.reserve(request.views.size());

    const DrawRange opaque{.first = 0, .count = frame.items.size()};
    DrawRange casters{};
    DrawRange shadowedOpaque = opaque;
    bool needsPointShadowInputs = false;
    const auto hasCamera = [](const RenderView& view) {
        return view.camera.has_value();
    };
    const bool canPrepareShadows =
        m_shadows && light->intensity > 0.0f &&
        std::ranges::any_of(request.views, hasCamera) &&
        hasShadowDrawCandidates(frame.items, *m_shadows);
    if (canPrepareShadows) {
        const auto receivers = resolveShadowReceivers(*m_shadows, lookupShader);
        if (not receivers) {
            return Error::unexpected(receivers.error());
        }
        const auto directionalReceiver =
            [&](const RenderItem& item) -> const ShadowReceiver* {
            const auto receiver = receivers->find(item.shader);
            const bool usesReceiver = not item.primitives.empty() &&
                                      receiver != receivers->end() &&
                                      receiver->second.directional;
            return usesReceiver ? &receiver->second : nullptr;
        };
        const bool hasDirectionalReceiver =
            std::ranges::any_of(frame.items, [&](const RenderItem& item) {
                return directionalReceiver(item) != nullptr;
            });
        if (hasDirectionalReceiver) {
            const auto r =
                validateRigidShadowShader(m_shadows->rigidDepth, lookupShader);
            if (not r) {
                return Error::unexpected(r.error());
            }
            auto casterItems = makeShadowCasters(frame.items, *m_shadows);
            if (not casterItems) {
                return Error::unexpected(casterItems.error());
            }

            const bool needsOrdinaryDraws =
                not std::ranges::all_of(request.views, hasCamera);
            frame.items.reserve(
                opaque.count + casterItems->size() +
                (needsOrdinaryDraws ? opaque.count : 0)
            );
            if (needsOrdinaryDraws) {
                auto colorItems = frame.items;
                shadowedOpaque.first = opaque.count;
                frame.items.append_range(std::views::as_rvalue(colorItems));
            }

            auto colorItems =
                std::span(frame.items)
                    .subspan(shadowedOpaque.first, shadowedOpaque.count);
            for (auto& item : colorItems) {
                if (const auto* receiver = directionalReceiver(item)) {
                    item.shader = receiver->shader;
                    needsPointShadowInputs |= receiver->point;
                }
            }

            casters = {
                .first = frame.items.size(), .count = casterItems->size()
            };
            frame.items.append_range(std::views::as_rvalue(*casterItems));
        }
    }

    for (auto& view : request.views) {
        const bool shadowed = m_shadows && casters.count > 0 && view.camera;
        const FrameDepthId id{frame.depthTextures.size()};
        if (shadowed) {
            const auto projection = DirectionalShadowProjection::fit(
                *view.camera, light->directionTo, m_shadows->coverage
            );
            if (not projection) {
                return Error::unexpected(projection.error());
            }

            const auto shadowView = ShaderParameterBlock::fromValue(
                Str{shadowViewBlock}, *projection
            );
            view.parameters.push_back(shadowView);
            if (needsPointShadowInputs) {
                view.parameters.push_back(
                    ShaderParameterBlock::fromValue(
                        Str{PointShadowParameters::blockName},
                        PointShadowParameters{}
                    )
                );
                view.parameters.push_back(
                    ShaderParameterBlock::fromValue(
                        Str{pointShadowDepthBlock}, FrameDepthTextureIndex{}
                    )
                );
            }
            const DepthTextureDescription texture{
                .width = m_shadows->resolution,
                .height = m_shadows->resolution,
            };
            if (const auto r = texture.validate(); not r) {
                return Error::unexpected(r.error());
            }
            frame.depthTextures.push_back(texture);
            const FrameDepthOutput output{.id = id};
            frame.passes.push_back(makeShadowPass(output, casters, shadowView));
        }

        auto pass = makeOpaquePass(
            std::move(view), request.clearColor, lighting,
            shadowed ? shadowedOpaque : opaque
        );
        if (not pass) {
            return Error::unexpected(pass.error());
        }
        if (shadowed) {
            pass->description.frameDepthReads.push_back(
                {id, Str{shadowDepthBlock}}
            );
        }
        frame.passes.push_back(std::move(*pass));
    }

    return frame;
}

}  // namespace sl
