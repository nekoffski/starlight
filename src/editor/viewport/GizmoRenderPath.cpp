#include "GizmoRenderPath.hh"

#include <utility>
#include <vector>

namespace sl::editor {

GizmoRenderPath::GizmoRenderPath(
    std::shared_ptr<const RenderPath> base, PrimitiveHandle primitive,
    ShaderHandle shader, GizmoLayout layout
)
    : m_base(std::move(base)),
      m_primitive(primitive),
      m_shader(shader),
      m_layout(std::move(layout)) {}

Result<FramePlan> GizmoRenderPath::prepare(
    RenderRequest request, const PrepareContext& context
) const {
    if (request.views.size() != 1) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Transform handles require one view"
        );
    }

    const auto target = request.views.front().target;
    auto frame = m_base->prepare(std::move(request), context);
    if (not frame || m_layout.triangles.empty()) {
        return frame;
    }

    const auto clip = [&](Vec2f p) {
        return p / m_layout.size * Vec2f{2, -2} + Vec2f{-1, 1};
    };

    struct TriangleParameters {
        Vec4f ab;
        Vec4f c;
        Vec4f color;
    };

    std::vector<DrawGroup> draws;
    draws.reserve(m_layout.triangles.size());
    for (const auto& triangle : m_layout.triangles) {
        const TriangleParameters parameters{
            Vec4f{clip(triangle.a), clip(triangle.b)},
            Vec4f{clip(triangle.c), 0, 0},
            triangle.color,
        };
        draws.push_back({
            .primitives = {{.primitive = m_primitive}},
            .shader = m_shader,
            .parameters = {
                ShaderParameterBlock::fromValue("triangle", parameters),
            },
        });
    }

    const ColorAttachmentPlan colorAttachment{
        .target = target,
        .loadOp = LoadOp::load,
        .storeOp = StoreOp::store,
    };
    auto drawGroups = std::make_shared<const DrawGroupList>(std::move(draws));

    frame->passes.push_back({
        .description =
            {
                .label = "Transform gizmo",
                .colorAttachments = {colorAttachment},
            },
        .drawLists = {{.draws = std::move(drawGroups)}},
    });
    return frame;
}

}  // namespace sl::editor
