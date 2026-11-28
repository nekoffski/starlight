#include "ForwardRenderPath.hh"

#include <cmath>

namespace sl {
namespace {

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
    const ShaderParameterBlock& lighting, u64 itemCount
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
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
        .parameters = std::move(view.parameters),
        .itemCount = itemCount,
    };
}

Result<PreparedFrame> makeForwardFrame(RenderRequest&& request) {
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

    for (auto& view : request.views) {
        auto pass = makeOpaquePass(
            std::move(view), request.clearColor, lighting, frame.items.size()
        );
        if (not pass) {
            return Error::unexpected(pass.error());
        }
        frame.passes.push_back(std::move(*pass));
    }

    return frame;
}

}  // namespace

Result<PreparedFrame> ForwardRenderPath::prepare(RenderRequest request) const {
    return makeForwardFrame(std::move(request));
}

}  // namespace sl
