#include "ForwardRenderPath.hh"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

#include "starlight/renderer/core/TransformParameters.hh"

namespace sl {
namespace {

constexpr DepthState depthWrite{
    .compare = DepthCompare::less, .writeEnabled = true
};
constexpr std::string_view shadowViewBlock = "shadowView";
constexpr std::string_view shadowDepthBlock = "shadowDepth";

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

bool isShadowReceiver(const ShaderDescription& shader) {
    const auto hasDepthTable = std::ranges::any_of(
        shader.resourceTables, [](const ShaderResourceTable& table) {
            return std::ranges::contains(
                table.arrays, ShaderResourceKind::depthTexture,
                &ShaderResourceArray::kind
            );
        }
    );

    return shader.entryPoints.contains(ShaderStage::vertex) &&
           shader.entryPoints.contains(ShaderStage::fragment) &&
           hasUniform(shader, shadowViewBlock, sizeof(Mat4f)) &&
           hasUniform(shader, shadowDepthBlock, sizeof(Vec4u)) && hasDepthTable;
}

Result<Vec4f> directionalLightValue(
    std::span<const DirectionalLightRef> lights
) {
    if (lights.size() > 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "The forward path supports one directional light"
        );
    }
    if (lights.empty()) {
        return Vec4f{0.0f};
    }
    if (not lights.front()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Missing directional light reference"
        );
    }

    const auto& light = *lights.front();
    const glm::dvec3 direction{light.directionTo};
    const auto length = std::hypot(direction.x, direction.y, direction.z);
    const bool valid = std::isfinite(length) && length > 0.0 &&
                       std::isfinite(light.intensity) &&
                       light.intensity >= 0.0f;
    if (not valid) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid directional light"
        );
    }

    return Vec4f{Vec3f{direction / length}, light.intensity};
}

Result<PreparedPass> makeOpaquePass(
    RenderView&& view, const Vec4f& clearColor,
    const ShaderParameterBlock& lighting, DrawRange draws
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
    view.parameters.push_back(lighting);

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

Opt<ShaderHandle> shadowReceiver(
    const RenderItem& item, const ForwardShadowSettings& shadows
) {
    const auto program = shadows.shaders.find(item.shader);
    if (item.primitives.empty() || program == shadows.shaders.end()) {
        return {};
    }
    return program->second.receiver;
}

Result<std::vector<RenderItem>> makeShadowCasters(
    std::span<const RenderItem> items, const ForwardShadowSettings& shadows
) {
    const bool hasReceiver =
        std::ranges::any_of(items, [&](const RenderItem& item) {
            return shadowReceiver(item, shadows).has_value();
        });
    if (not hasReceiver) {
        return std::vector<RenderItem>{};
    }

    std::vector<RenderItem> casters;
    for (const auto& item : items) {
        const auto program = shadows.shaders.find(item.shader);
        const bool compatible = program != shadows.shaders.end() &&
                                program->second.supportsRigidDepth;
        if (not compatible || not item.castsShadows ||
            item.primitives.empty()) {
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

Result<void> validateShadowShaders(
    const ForwardShadowSettings& shadows,
    const RenderPath::ShaderLookup& lookupShader
) {
    if (not lookupShader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Missing shadow shader lookup"
        );
    }

    const auto* caster = lookupShader(shadows.rigidDepth);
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

    for (const auto& [color, roles] : shadows.shaders) {
        if (not lookupShader(color)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unknown forward shadow color shader"
            );
        }
        if (const auto receiver = roles.receiver; receiver) {
            const auto* shader = lookupShader(*receiver);
            if (*receiver == color || not shader ||
                not isShadowReceiver(*shader)) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Invalid forward shadow receiver shader"
                );
            }
        }
    }
    return {};
}

}  // namespace

ForwardRenderPath::ForwardRenderPath(const ForwardShadowSettings& shadows)
    : m_shadows(shadows) {}

Result<PreparedFrame> ForwardRenderPath::prepare(
    RenderRequest request, const ShaderLookup& lookupShader
) const {
    const auto light = directionalLightValue(request.scene.directionalLights);
    if (not light) {
        return Error::unexpected(light.error());
    }
    const auto lighting =
        ShaderParameterBlock::fromValue("forwardLighting", *light);

    PreparedFrame frame{
        .items = std::move(request.scene.items),
        .resources = std::move(request.resources),
    };
    frame.passes.reserve(request.views.size());

    const DrawRange opaque{.first = 0, .count = frame.items.size()};
    DrawRange casters{};
    DrawRange shadowedOpaque = opaque;
    const auto hasCamera = [](const RenderView& view) {
        return view.camera.has_value();
    };
    const bool canPrepareShadows =
        m_shadows && light->w > 0.0f &&
        std::ranges::any_of(request.views, hasCamera);
    if (canPrepareShadows) {
        auto casterItems = makeShadowCasters(frame.items, *m_shadows);
        if (not casterItems) {
            return Error::unexpected(casterItems.error());
        }
        if (not casterItems->empty()) {
            const auto r = validateShadowShaders(*m_shadows, lookupShader);
            if (not r) {
                return Error::unexpected(r.error());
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
                const auto shader = shadowReceiver(item, *m_shadows);
                if (shader) {
                    item.shader = *shader;
                }
            }

            casters = {
                .first = frame.items.size(), .count = casterItems->size()
            };
            frame.items.append_range(std::views::as_rvalue(*casterItems));
        }
    }

    u32 nextDepthId = 0;
    for (auto& view : request.views) {
        const bool shadowed = m_shadows && casters.count > 0 && view.camera;
        const FrameDepthId id{nextDepthId};
        if (shadowed) {
            const auto projection = DirectionalShadowProjection::fit(
                *view.camera, Vec3f{*light}, m_shadows->coverage
            );
            if (not projection) {
                return Error::unexpected(projection.error());
            }

            const auto shadowView = ShaderParameterBlock::fromValue(
                Str{shadowViewBlock}, *projection
            );
            view.parameters.push_back(shadowView);
            const FrameDepthOutput output{
                .id = id,
                .texture = {
                    .width = m_shadows->resolution,
                    .height = m_shadows->resolution
                },
            };
            if (const auto r = output.validate(); not r) {
                return Error::unexpected(r.error());
            }
            frame.passes.push_back(makeShadowPass(output, casters, shadowView));
            ++nextDepthId;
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
