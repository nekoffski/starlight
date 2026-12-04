#include "ForwardRenderPath.hh"

#include <ranges>
#include <span>
#include <utility>

namespace sl {
namespace {

RenderGraphPassDescription surfaceAttachments(
    SurfaceHandle target, const Vec4f& clearColor
) {
    return {
        .colorAttachments = {{
            .target = target,
            .loadOp = LoadOp::clear,
            .storeOp = StoreOp::store,
            .clearColor = clearColor,
        }},
        .depthAttachment = DepthAttachment{},
        .unavailableSurface = UnavailableSurfacePolicy::skipPass,
    };
}

Result<PreparedPass> makeOpaquePass(
    RenderView&& view, ForwardViewLighting&& viewLighting,
    std::span<const ShaderParameterBlock> lighting,
    RenderGraphPassDescription&& description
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
    return PreparedPass{
        .description = std::move(description),
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
        .parameters = std::move(view.parameters),
        .firstItem = viewLighting.draws.first,
        .itemCount = viewLighting.draws.count,
    };
}

struct HdrViewInputs {
    const ToneMappingSettings& toneMapping;
    const Vec4f& clearColor;
    std::span<const ShaderParameterBlock> lightParameters;
};

Result<PreparedFrame> prepareHdrView(
    PreparedFrame&& frame, RenderView&& view, ForwardViewLighting&& lighting,
    const HdrViewInputs& inputs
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
    if (lighting.shadowPass) {
        frame.passes.push_back(std::move(*lighting.shadowPass));
    }

    RenderGraphPassDescription attachments{
        .frameDepthOutput =
            FrameDepthOutput{.id = sceneDepth, .storeOp = StoreOp::discard},
        .frameColorOutput =
            FrameColorOutput{.id = sceneColor, .clearColor = inputs.clearColor},
    };
    auto opaque = makeOpaquePass(
        std::move(view), std::move(lighting), inputs.lightParameters,
        std::move(attachments)
    );
    if (not opaque) {
        return Error::unexpected(opaque.error());
    }
    frame.passes.push_back(std::move(*opaque));

    auto toneMapping = prepareToneMapping(
        surface, sceneColor, frame.items.size(), inputs.toneMapping
    );
    if (not toneMapping) {
        return Error::unexpected(toneMapping.error());
    }
    frame.items.push_back(std::move(toneMapping->item));
    frame.passes.push_back(std::move(toneMapping->pass));
    return std::move(frame);
}

}  // namespace

ForwardRenderPath::ForwardRenderPath(const ForwardShadowSettings& shadows)
    : m_lighting(shadows) {}

ForwardRenderPath::ForwardRenderPath(ForwardShadowSettings&& shadows)
    : m_lighting(std::move(shadows)) {}

ForwardRenderPath ForwardRenderPath::hdr(
    const ToneMappingSettings& toneMapping, ForwardLightingMode&& lighting
) {
    ForwardRenderPath path;
    path.m_lighting = std::move(lighting);
    path.m_recipe = HdrRecipe{.toneMapping = toneMapping};
    return path;
}

Result<PreparedFrame> ForwardRenderPath::prepare(
    RenderRequest request, const ShaderLookup& lookupShader
) const {
    auto lighting = planForwardLighting(
        std::move(request.scene), request.views, m_lighting, lookupShader
    );
    if (not lighting) {
        return Error::unexpected(lighting.error());
    }

    PreparedFrame frame{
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
    if (const auto* hdr = std::get_if<HdrRecipe>(&m_recipe)) {
        if (request.views.size() != 1) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "HDR requires exactly one view"
            );
        }
        const HdrViewInputs inputs{
            .toneMapping = hdr->toneMapping,
            .clearColor = request.clearColor,
            .lightParameters = lighting->parameters,
        };
        return prepareHdrView(
            std::move(frame), std::move(request.views.front()),
            std::move(lighting->views.front()), inputs
        );
    }

    log::expect(
        std::holds_alternative<SurfaceRecipe>(m_recipe),
        "Invalid forward surface recipe"
    );
    for (auto [view, viewLighting] :
         std::views::zip(request.views, lighting->views)) {
        if (viewLighting.shadowPass) {
            frame.passes.push_back(std::move(*viewLighting.shadowPass));
        }

        auto pass = makeOpaquePass(
            std::move(view), std::move(viewLighting), lighting->parameters,
            surfaceAttachments(view.target, request.clearColor)
        );
        if (not pass) {
            return Error::unexpected(pass.error());
        }
        frame.passes.push_back(std::move(*pass));
    }

    return frame;
}

}  // namespace sl
