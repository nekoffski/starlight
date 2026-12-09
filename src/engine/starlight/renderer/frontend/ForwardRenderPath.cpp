#include "ForwardRenderPath.hh"

#include <ranges>
#include <span>
#include <utility>

#include "starlight/renderer/sky/SkyboxDrawFactory.hh"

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
        .batches = {{
            .firstItem = viewLighting.draws.first,
            .itemCount = viewLighting.draws.count,
            .depth = {.compare = DepthCompare::less, .writeEnabled = true},
        }},
    };
}

struct SceneViewInputs {
    const Vec4f& clearColor;
    std::span<const ShaderParameterBlock> lightParameters;
    const RenderBackground& background;
    const RenderPath::ShaderLookup& lookupShader;
};

Result<FramePlan> appendScenePass(
    FramePlan&& frame, RenderView&& view, ForwardViewLighting&& lighting,
    FramePassDescription&& attachments, const SceneViewInputs& inputs
) {
    const auto* camera = view.camera ? &*view.camera : nullptr;
    if (lighting.shadowPass) {
        frame.passes.push_back(std::move(*lighting.shadowPass));
    }

    auto pass = makeOpaquePass(
        std::move(view), std::move(lighting), inputs.lightParameters,
        std::move(attachments)
    );
    if (not pass) {
        return Error::unexpected(pass.error());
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
        auto item = SkyboxDrawFactory::forView(*skybox, *camera, *shader);
        if (not item) {
            return Error::unexpected(item.error());
        }
        pass->description.label = "Scene Pass";
        pass->batches.push_back({
            .firstItem = frame.items.size(),
            .itemCount = 1,
            .depth = {.compare = DepthCompare::equal},
        });
        frame.resources.mergeWith(item->sampledResources);
        frame.items.push_back(std::move(*item));
    }
    frame.passes.push_back(std::move(*pass));
    return std::move(frame);
}

struct HdrScene {
    FramePlan frame;
    SurfaceHandle surface;
    FrameColorId color;
};

Result<HdrScene> prepareHdrScene(
    FramePlan&& frame, RenderView&& view, ForwardViewLighting&& lighting,
    const SceneViewInputs& inputs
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
            .target = Depth2D{sceneDepth}, .storeOp = StoreOp::discard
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
        .frame = std::move(*scene), .surface = surface, .color = sceneColor
    };
}

Result<FramePlan> finishHdrView(
    HdrScene&& scene, const ToneMappingSettings& toneMapping,
    const BloomMode& bloomMode
) {
    auto& frame = scene.frame;
    // Bind both shader inputs using the single scene texture when bloom is off.
    ToneMappingInputs compositeInputs{
        .destination = scene.surface,
        .sceneColor = scene.color,
        .bloomColor = scene.color,
    };
    if (const auto* settings = std::get_if<BloomSettings>(&bloomMode)) {
        const BloomFilterInputs inputs{
            .colorTextures = frame.colorTextures,
            .source = scene.color,
            .firstItem = frame.items.size(),
            .fullscreenTriangle = toneMapping.fullscreenTriangle,
        };
        auto bloom = prepareBloomFilter(inputs, settings->filters);
        if (not bloom) {
            return Error::unexpected(bloom.error());
        }
        for (auto& filter : bloom->passes) {
            frame.colorTextures.push_back(filter.texture);
            frame.items.push_back(std::move(filter.item));
            frame.passes.push_back(std::move(filter.pass));
        }
        compositeInputs.bloomColor = bloom->output;
        compositeInputs.bloomStrength = settings->strength;
    }

    compositeInputs.firstItem = frame.items.size();
    auto composite = prepareToneMapping(compositeInputs, toneMapping);
    if (not composite) {
        return Error::unexpected(composite.error());
    }
    frame.items.push_back(std::move(composite->item));
    frame.passes.push_back(std::move(composite->pass));
    return std::move(scene.frame);
}

Result<FramePlan> prepareSurfaceViews(
    FramePlan&& frame, std::vector<RenderView>&& views,
    std::vector<ForwardViewLighting>&& lightingViews,
    const SceneViewInputs& inputs
) {
    for (auto [view, lighting] : std::views::zip(views, lightingViews)) {
        auto attachments = surfaceAttachments(view.target, inputs.clearColor);
        auto scene = appendScenePass(
            std::move(frame), std::move(view), std::move(lighting),
            std::move(attachments), inputs
        );
        if (not scene) {
            return Error::unexpected(scene.error());
        }
        frame = std::move(*scene);
    }

    return std::move(frame);
}

}  // namespace

ForwardRenderPath::ForwardRenderPath(const ForwardShadowSettings& shadows)
    : m_lighting(shadows) {}

ForwardRenderPath::ForwardRenderPath(ForwardShadowSettings&& shadows)
    : m_lighting(std::move(shadows)) {}

Result<FramePlan> ForwardRenderPath::prepare(
    RenderRequest request, const ShaderLookup& lookupShader
) const {
    const auto background = request.scene.background;
    auto lighting = planForwardLighting(
        std::move(request.scene), request.views, m_lighting, lookupShader
    );
    if (not lighting) {
        return Error::unexpected(lighting.error());
    }

    FramePlan frame{
        .items = std::move(lighting->items),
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
    };
    const auto* output = std::get_if<ToneMappedOutput>(&m_output);
    if (not output) {
        return prepareSurfaceViews(
            std::move(frame), std::move(request.views),
            std::move(lighting->views), inputs
        );
    }

    if (request.views.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "HDR requires exactly one view"
        );
    }
    auto scene = prepareHdrScene(
        std::move(frame), std::move(request.views.front()),
        std::move(lighting->views.front()), inputs
    );
    if (not scene) {
        return Error::unexpected(scene.error());
    }
    return finishHdrView(std::move(*scene), output->settings, m_bloom);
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

Result<ForwardRenderPath> ForwardRenderPathBuilder::build() const {
    const auto* output =
        std::get_if<ForwardRenderPath::ToneMappedOutput>(&m_path.m_output);
    if (const auto* bloom = std::get_if<BloomSettings>(&m_path.m_bloom)) {
        if (not output) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Bloom requires tone mapping"
            );
        }
        if (const auto r = validateBloomStrength(bloom->strength); not r) {
            return Error::unexpected(r.error());
        }
    }
    if (output) {
        if (const auto r = output->settings.validateExposure(); not r) {
            return Error::unexpected(r.error());
        }
    }
    return m_path;
}

}  // namespace sl
