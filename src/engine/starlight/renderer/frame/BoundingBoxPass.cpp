#include "BoundingBoxPass.hh"

#include <memory>
#include <utility>
#include <vector>

#include "RenderScene.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"

namespace sl {

Result<void> BoundingBoxPass::append(
    FramePlan& frame, const RenderView& view, FrameDepthId sceneDepth,
    const BoundingBoxDraws& boxDraws
) {
    if (boxDraws.boxes.empty()) {
        return {};
    }

    if (not view.camera) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bounding box display requires a camera"
        );
    }

    // Matches the float4 layout of the shader constant buffer.
    struct BoxParameters {
        Vec4f center;
        Vec4f halfExtents;
        Vec4f color;
    };
    std::vector<DrawGroup> draws;
    draws.reserve(boxDraws.boxes.size());
    for (const auto& box : boxDraws.boxes) {
        const BoxParameters parameters{
            .center = Vec4f{box.center, 0},
            .halfExtents = Vec4f{box.halfExtents, 0},
            .color = box.color
        };
        draws.push_back(
            {.primitives = {{.primitive = boxDraws.primitive}},
             .shader = boxDraws.shader,
             .parameters = {ShaderParameterBlock::fromValue("box", parameters)}}
        );
    }

    FramePassDescription description{
        .label = "Bounding boxes",
        .colorAttachments =
            {{.target = view.target,
              .loadOp = LoadOp::load,
              .storeOp = StoreOp::store}},
        .frameDepthReads = {{sceneDepth, "sceneDepthIndex"}},
    };
    frame.passes.push_back(
        {.description = std::move(description),
         .parameters = {ShaderParameterBlock::fromValue("view", *view.camera)},
         .drawLists = {
             {.draws = std::make_shared<const DrawGroupList>(std::move(draws))}
         }}
    );
    return {};
}

}  // namespace sl
