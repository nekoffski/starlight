#include "ForwardRenderPath.hh"

namespace sl {
namespace {

PreparedPass makeOpaquePass(
    RenderView&& view, const Vec4f& clearColor, u64 itemCount
) {
    return {
        .label = "Opaque Pass",
        .colorAttachments = {{
            .target = view.target,
            .loadOp = LoadOp::clear,
            .storeOp = StoreOp::store,
            .clearColor = clearColor,
        }},
        .depthAttachment = DepthAttachment{},
        .depth = {.compare = DepthCompare::less, .writeEnabled = true},
        .parameters = std::move(view.parameters),
        .itemCount = itemCount,
    };
}

PreparedFrame makeForwardFrame(RenderRequest&& request) {
    PreparedFrame frame{
        .items = std::move(request.scene.items),
        .resources = std::move(request.resources),
    };
    frame.passes.reserve(request.views.size());

    for (auto& view : request.views) {
        frame.passes.push_back(makeOpaquePass(
            std::move(view), request.clearColor, frame.items.size()
        ));
    }

    return frame;
}

}  // namespace

Result<PreparedFrame> ForwardRenderPath::prepare(RenderRequest request) const {
    return makeForwardFrame(std::move(request));
}

}  // namespace sl
