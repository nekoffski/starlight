#include "ForwardRenderPath.hh"

#include <ranges>
#include <span>
#include <utility>

namespace sl {
namespace {

Result<PreparedPass> makeOpaquePass(
    RenderView&& view, const Vec4f& clearColor,
    std::span<const ShaderParameterBlock> lighting,
    ForwardViewLighting&& viewLighting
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
        .frameDepthReads = std::move(viewLighting.shadowReads),
    };
    return PreparedPass{
        .description = std::move(description),
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
        .parameters = std::move(view.parameters),
        .firstItem = viewLighting.draws.first,
        .itemCount = viewLighting.draws.count,
    };
}

}  // namespace

ForwardRenderPath::ForwardRenderPath(const ForwardShadowSettings& shadows)
    : m_lighting(shadows) {}

ForwardRenderPath::ForwardRenderPath(ForwardShadowSettings&& shadows)
    : m_lighting(std::move(shadows)) {}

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
    for (auto [view, viewLighting] :
         std::views::zip(request.views, lighting->views)) {
        if (viewLighting.shadowPass) {
            frame.passes.push_back(std::move(*viewLighting.shadowPass));
        }

        auto pass = makeOpaquePass(
            std::move(view), request.clearColor, lighting->parameters,
            std::move(viewLighting)
        );
        if (not pass) {
            return Error::unexpected(pass.error());
        }
        frame.passes.push_back(std::move(*pass));
    }

    return frame;
}

}  // namespace sl
