#pragma once

#include <memory>

#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/RenderResource.hh"

class QWidget;

namespace sl {
class RendererProxy;
}

namespace sl::editor {

class MetalViewportSurface final {
   public:
    struct Target {
        SurfaceHandle handle;
        Vec2u drawableSize;
    };

    explicit MetalViewportSurface(RendererProxy renderer);
    ~MetalViewportSurface();

    Result<Opt<Target>> update(const QWidget& widget);
    Result<void> detach();

   private:
    struct Binding;
    std::unique_ptr<Binding> m_binding;
};

}  // namespace sl::editor
