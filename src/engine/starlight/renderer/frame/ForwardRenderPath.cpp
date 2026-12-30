#include "ForwardRenderPath.hh"

#include <memory>
#include <ranges>
#include <span>
#include <utility>

#include "BoundingBoxPass.hh"
#include "starlight/renderer/sky/SkyboxDrawBuilder.hh"

namespace sl {
namespace {

FramePassDescription surfaceAttachments(
    SurfaceHandle target, const Vec4f& clearColor
) {
    return {
        .colorAttachments = {{
            .target = target,
            .loadOp = LoadOp::clear,
            .storeOp = StoreOp::store,
            .clearColor = clearColor,
        }},
        .depthAttachment =
            PassDepth{.target = WindowDepth{}, .storeOp = StoreOp::discard},
        .unavailableSurface = UnavailableSurfacePolicy::skipPass,
    };
}

Result<PassPlan> makeOpaquePass(
    RenderView&& view, ForwardViewLighting&& viewLighting,
    std::span<const ShaderParameterBlock> lighting,
    FramePassDescription&& description
) {
    view.parameters.append_range(
        std::views::as_rvalue(viewLighting.parameters)
    );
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

    description.label = "Opaque Pass";
    description.frameDepthReads = std::move(viewLighting.shadowReads);
    return PassPlan{
        .description = std::move(description),
        .parameters = std::move(view.parameters),
        .drawLists = {{
            .draws = std::move(viewLighting.draws),
            .depth = {.compare = DepthCompare::less, .writeEnabled = true},
        }},
    };
}

struct SceneViewInputs {
    const Vec4f& clearColor;
    std::span<const ShaderParameterBlock> lightParameters;
    const RenderBackground& background;
    const RenderPath::ShaderLookup& lookupShader;
    const AmbientOcclusionSettings* occlusion;
};

Result<void> appendAmbientDepth(
    FramePlan& frame, PassPlan& scene, const RenderView& view,
    const SceneViewInputs& inputs
) {
    auto& opaque = scene.drawLists.front();
    auto prepared = AmbientOcclusion::prepare({
        .draws = *opaque.draws,
        .camera = view.camera,
        .size = view.drawableSize,
        .lookupShader = inputs.lookupShader,
        .settings = *inputs.occlusion,
    });
    if (not prepared) {
        return Error::unexpected(prepared.error());
    }
    if (not prepared->depth) {
        return {};
    }

    const FrameDepthId depth{frame.depthTextures.size()};
    const auto size = view.drawableSize;
    frame.depthTextures.push_back({.width = size.x, .height = size.y});
    frame.passes.push_back({
        .description =
            {
                .label = "Ambient Depth Pass",
                .depthAttachment = PassDepth{.target = Depth2D{depth}},
            },
        .parameters = {ShaderParameterBlock::fromValue("view", *view.camera)},
        .drawLists = {
            {.draws = std::move(prepared->depth), .depth = opaque.depth}
        },
    });
    opaque.draws = std::move(prepared->receivers);
    scene.description.frameDepthReads.push_back({depth, "ambientDepthIndex"});
    scene.parameters.push_back(std::move(prepared->parameters));
    return {};
}

Result<FramePlan> appendScenePass(
    FramePlan&& frame, RenderView&& view, ForwardViewLighting&& lighting,
    FramePassDescription&& attachments, const SceneViewInputs& inputs
) {
    const auto* camera = view.camera ? &*view.camera : nullptr;
    frame.passes.append_range(std::views::as_rvalue(lighting.shadowPasses));

    auto pass = makeOpaquePass(
        std::move(view), std::move(lighting), inputs.lightParameters,
        std::move(attachments)
    );
    if (not pass) {
        return Error::unexpected(pass.error());
    }

    if (inputs.occlusion && inputs.occlusion->strength > 0) {
        const auto result = appendAmbientDepth(frame, *pass, view, inputs);
        if (not result) {
            return Error::unexpected(result.error());
        }
    }

    const auto* skybox = std::get_if<SkyboxBackground>(&inputs.background);
    if (camera && skybox) {
        const auto* shader =
            inputs.lookupShader ? inputs.lookupShader(skybox->shader) : nullptr;
        if (not shader) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Skybox requires a live shader"
            );
        }
        auto skyDraw = SkyboxDrawBuilder::makeDraw(*skybox, *camera, *shader);
        if (not skyDraw) {
            return Error::unexpected(skyDraw.error());
        }
        frame.resources.mergeWith(skyDraw->sampledResources);
        std::vector<DrawGroup> skyDraws;
        skyDraws.push_back(std::move(*skyDraw));
        pass->description.label = "Scene Pass";
        pass->drawLists.push_back({
            .draws = std::make_shared<const DrawGroupList>(std::move(skyDraws)),
            .depth = {.compare = DepthCompare::equal},
        });
    }
    frame.passes.push_back(std::move(*pass));
    return std::move(frame);
}

struct HdrScene {
    FramePlan frame;
    SurfaceHandle surface;
    FrameColorId color;
    FrameDepthId depth;
};

Result<HdrScene> prepareHdrScene(
    FramePlan&& frame, RenderView&& view, ForwardViewLighting&& lighting,
    const SceneViewInputs& inputs, bool storeDepth
) {
    const auto surface = view.target;
    const auto size = view.drawableSize;
    const ColorTextureDescription color{.width = size.x, .height = size.y};
    if (const auto r = color.validate(); not r) {
        return Error::unexpected(r.error());
    }

    const FrameColorId sceneColor{frame.colorTextures.size()};
    const FrameDepthId sceneDepth{frame.depthTextures.size()};
    frame.colorTextures.push_back(color);
    frame.depthTextures.push_back({.width = size.x, .height = size.y});
    frame.requiredDrawable = DrawableExtent{surface, size};
    FramePassDescription attachments{
        .colorAttachments = {{
            .target = sceneColor,
            .loadOp = LoadOp::clear,
            .clearColor = inputs.clearColor,
        }},
        .depthAttachment = PassDepth{
            .target = Depth2D{sceneDepth},
            .storeOp = storeDepth ? StoreOp::store : StoreOp::discard
        },
    };
    auto scene = appendScenePass(
        std::move(frame), std::move(view), std::move(lighting),
        std::move(attachments), inputs
    );
    if (not scene) {
        return Error::unexpected(scene.error());
    }

    return HdrScene{
        .frame = std::move(*scene),
        .surface = surface,
        .color = sceneColor,
        .depth = sceneDepth
    };
}

Result<FramePlan> finishHdrView(
    HdrScene&& scene, const ToneMappingSettings& toneMapping,
    const BloomMode& bloomMode, const HeightFogSettings* fog,
    const Opt<CameraMatrices>& camera
) {
    auto& frame = scene.frame;
    if (fog) {
        if (not camera) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Height fog requires a camera"
            );
        }
        const HeightFog::Inputs inputs{
            .color = scene.color,
            .depth = scene.depth,
            .camera = *camera,
            .fullscreenTriangle = toneMapping.fullscreenTriangle,
        };
        const auto fogged = HeightFog::append(frame, inputs, *fog);
        if (not fogged) {
            return Error::unexpected(fogged.error());
        }
        scene.color = *fogged;
    }

    // Bind both shader inputs using the single scene texture when bloom is off.
    ToneMapping::Inputs compositeInputs{
        .destination = scene.surface,
        .sceneColor = scene.color,
        .bloomColor = scene.color,
    };
    if (const auto* settings = std::get_if<BloomSettings>(&bloomMode)) {
        const Bloom::Inputs bloomInputs{
            .source = scene.color,
            .fullscreenTriangle = toneMapping.fullscreenTriangle,
            .shaders = settings->filters,
        };
        const auto bloom = Bloom::append(frame, bloomInputs);
        if (not bloom) {
            return Error::unexpected(bloom.error());
        }
        compositeInputs.bloomColor = *bloom;
        compositeInputs.bloomStrength = settings->strength;
    }

    const auto r = ToneMapping::append(frame, compositeInputs, toneMapping);
    if (not r) {
        return Error::unexpected(r.error());
    }
    return std::move(scene.frame);
}

Result<FramePlan> prepareSurfaceViews(
    FramePlan&& frame, std::vector<RenderView>&& views,
    std::vector<ForwardViewLighting>&& lightingViews,
    const SceneViewInputs& inputs, const BoundingBoxDraws& boxDraws
) {
    for (auto [view, lighting] : std::views::zip(views, lightingViews)) {
        auto attachments = surfaceAttachments(view.target, inputs.clearColor);
        const auto overlayView = RenderView{
            .target = view.target,
            .camera = view.camera,
            .drawableSize = view.drawableSize
        };

        const FrameDepthId sceneDepth{frame.depthTextures.size()};
        if (not boxDraws.boxes.empty()) {
            const auto size = view.drawableSize;
            frame.depthTextures.push_back({.width = size.x, .height = size.y});
            frame.requiredDrawable = DrawableExtent{view.target, size};
            attachments.depthAttachment = PassDepth{
                .target = Depth2D{sceneDepth}, .storeOp = StoreOp::store
            };
            attachments.unavailableSurface = UnavailableSurfacePolicy::fail;
        }

        auto scene = appendScenePass(
            std::move(frame), std::move(view), std::move(lighting),
            std::move(attachments), inputs
        );
        if (not scene) {
            return Error::unexpected(scene.error());
        }
        frame = std::move(*scene);

        if (const auto overlay = BoundingBoxPass::append(
                frame, overlayView, sceneDepth, boxDraws
            );
            not overlay) {
            return Error::unexpected(overlay.error());
        }
    }

    return std::move(frame);
}

}  // namespace

ForwardRenderPath::ForwardRenderPath(const ForwardShadowSettings& shadows)
    : m_lighting(shadows) {}

ForwardRenderPath::ForwardRenderPath(ForwardShadowSettings&& shadows)
    : m_lighting(std::move(shadows)) {}

Result<FramePlan> ForwardRenderPath::prepare(
    RenderRequest request, const PrepareContext& context
) const {
    const auto& lookupShader = context.lookupShader;
    const auto background = request.scene.background;
    if (request.scene.specularEnvironment) {
        request.resources.mergeWith(
            request.scene.specularEnvironment->resources()
        );
    }
    auto lighting = planForwardLighting(
        std::move(request.scene), request.views, m_lighting, context
    );
    if (not lighting) {
        return Error::unexpected(lighting.error());
    }

    FramePlan frame{
        .passes = std::move(lighting->sharedShadowPasses),
        .depthTextures = std::move(lighting->depthTextures),
        .resources = std::move(request.resources),
    };
    const auto& lightingResources = lighting->resources;
    if (not lightingResources.textures.empty() ||
        not lightingResources.samplers.empty()) {
        frame.resources.mergeWith(lightingResources);
    }

    log::expect(
        lighting->views.size() == request.views.size(),
        "Forward lighting must plan every view"
    );
    const SceneViewInputs inputs{
        .clearColor = request.clearColor,
        .lightParameters = lighting->parameters,
        .background = background,
        .lookupShader = lookupShader,
        .occlusion = m_ambientOcclusion ? &*m_ambientOcclusion : nullptr,
    };

    const bool showBoxes = not request.boundingBoxes.boxes.empty();
    if (showBoxes && request.views.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bounding box display requires exactly one view"
        );
    }

    const auto* output = std::get_if<ToneMappedOutput>(&m_output);
    if (not output) {
        return prepareSurfaceViews(
            std::move(frame), std::move(request.views),
            std::move(lighting->views), inputs, request.boundingBoxes
        );
    }

    if (request.views.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "HDR requires exactly one view"
        );
    }

    const auto& view = request.views.front();
    const auto overlayView = RenderView{
        .target = view.target,
        .camera = view.camera,
        .drawableSize = view.drawableSize
    };

    const auto* fog =
        m_heightFog && m_heightFog->density > 0.0f ? &*m_heightFog : nullptr;
    auto scene = prepareHdrScene(
        std::move(frame), std::move(request.views.front()),
        std::move(lighting->views.front()), inputs, showBoxes || fog
    );
    if (not scene) {
        return Error::unexpected(scene.error());
    }

    const auto sceneDepth = scene->depth;
    auto finished = finishHdrView(
        std::move(*scene), output->settings, m_bloom, fog, overlayView.camera
    );
    if (not finished) {
        return finished;
    }
    if (const auto overlay = BoundingBoxPass::append(
            *finished, overlayView, sceneDepth, request.boundingBoxes
        );
        not overlay) {
        return Error::unexpected(overlay.error());
    }
    return finished;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::useSurfaceOutput() {
    m_path.m_output = ForwardRenderPath::SurfaceOutput{};
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::useToneMapping(
    const ToneMappingSettings& settings
) {
    m_path.m_output = ForwardRenderPath::ToneMappedOutput{settings};
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::enableShadows(
    const ForwardShadowSettings& settings
) {
    m_path.m_lighting = settings;
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::disableShadows() {
    m_path.m_lighting = Unshadowed{};
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::enableBloom(
    const BloomSettings& settings
) {
    m_path.m_bloom = settings;
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::disableBloom() {
    m_path.m_bloom = DisabledBloom{};
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::enableAmbientOcclusion(
    const AmbientOcclusionSettings& settings
) {
    m_path.m_ambientOcclusion = settings;
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::disableAmbientOcclusion() {
    m_path.m_ambientOcclusion.reset();
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::enableHeightFog(
    const HeightFogSettings& settings
) {
    m_path.m_heightFog = settings;
    return *this;
}

ForwardRenderPathBuilder& ForwardRenderPathBuilder::disableHeightFog() {
    m_path.m_heightFog.reset();
    return *this;
}

Result<std::shared_ptr<const ForwardRenderPath>>
ForwardRenderPathBuilder::build() const {
    const auto* output =
        std::get_if<ForwardRenderPath::ToneMappedOutput>(&m_path.m_output);
    if (const auto* bloom = std::get_if<BloomSettings>(&m_path.m_bloom)) {
        if (not output) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Bloom requires tone mapping"
            );
        }
        if (const auto r = Bloom::validateStrength(bloom->strength); not r) {
            return Error::unexpected(r.error());
        }
    }
    if (m_path.m_ambientOcclusion) {
        if (not output) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Ambient occlusion requires tone mapping"
            );
        }
        if (const auto r = m_path.m_ambientOcclusion->validate(); not r) {
            return Error::unexpected(r.error());
        }
    }
    if (m_path.m_heightFog) {
        if (not output) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Height fog requires tone mapping"
            );
        }
        if (const auto r = m_path.m_heightFog->validate(); not r) {
            return Error::unexpected(r.error());
        }
    }
    if (output) {
        if (const auto r = output->settings.validateExposure(); not r) {
            return Error::unexpected(r.error());
        }
    }
    return std::make_shared<const ForwardRenderPath>(m_path);
}

}  // namespace sl
