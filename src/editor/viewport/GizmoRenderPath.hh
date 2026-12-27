#pragma once

#include <memory>

#include "GizmoLayout.hh"
#include "starlight/renderer/frame/RenderPath.hh"

namespace sl::editor {

class GizmoRenderPath final : public RenderPath {
   public:
    explicit GizmoRenderPath(
        std::shared_ptr<const RenderPath> base, PrimitiveHandle primitive,
        ShaderHandle shader, GizmoLayout layout
    );

    Result<FramePlan> prepare(
        RenderRequest request, const PrepareContext& context
    ) const override;

   private:
    std::shared_ptr<const RenderPath> m_base;
    PrimitiveHandle m_primitive;
    ShaderHandle m_shader;
    GizmoLayout m_layout;
};

}  // namespace sl::editor
