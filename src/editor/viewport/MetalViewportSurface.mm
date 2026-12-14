#include "MetalViewportSurface.hh"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <QWidget>
#include <utility>

#include "starlight/platform/metal/MetalRenderSurfaceProvider.hh"
#include "starlight/renderer/RendererProxy.hh"

namespace sl::editor {
namespace {

class ViewportSurfaceProvider final : public MetalRenderSurfaceProvider {
   public:
    explicit ViewportSurfaceProvider(CAMetalLayer* layer) : m_layer(layer) {}

    CA::MetalLayer* getLayer() override { return (__bridge CA::MetalLayer*)m_layer; }

   private:
    CAMetalLayer* m_layer;
};

}  // namespace

struct MetalViewportSurface::Binding {
    explicit Binding(RendererProxy proxy) : renderer(std::move(proxy)) {}

    RendererProxy renderer;
    CAMetalLayer* layer{};
    __weak NSWindow* window{};
    std::shared_ptr<ViewportSurfaceProvider> provider;
    Opt<SurfaceHandle> handle;
};

MetalViewportSurface::MetalViewportSurface(RendererProxy renderer)
    : m_binding(std::make_unique<Binding>(std::move(renderer))) {}

MetalViewportSurface::~MetalViewportSurface() {
    if (const auto retired = detach(); not retired) {
        log::error("Could not retire the viewport surface: {}", retired.error());
    }
}

Result<Opt<MetalViewportSurface::Target>> MetalViewportSurface::update(const QWidget& widget) {
    const auto ratio = widget.devicePixelRatioF();
    const auto pixels = widget.size() * ratio;
    if (not widget.isVisible() || pixels.isEmpty()) {
        return Opt<Target>{};
    }
    auto* view = (__bridge NSView*)reinterpret_cast<void*>(widget.winId());
    auto* window = view.window;
    if (not window || window.isMiniaturized || view.isHiddenOrHasHiddenAncestor) {
        return Opt<Target>{};
    }

    auto& binding = *m_binding;
    view.wantsLayer = YES;
    auto* backingLayer = view.layer;
    if (not backingLayer) {
        return Opt<Target>{};
    }
    const Vec2u size{u32(pixels.width()), u32(pixels.height())};
    const auto drawableSize = CGSizeMake(size.x, size.y);
    // Docking can change the Cocoa window while Qt keeps the backing layer.
    const bool hostChanged = binding.window != window || binding.layer.superlayer != backingLayer;
    if (binding.layer && hostChanged) {
        if (const auto retired = detach(); not retired) {
            return Error::unexpected(retired.error());
        }
    }

    if (not binding.handle) {
        auto* layer = [CAMetalLayer layer];
        layer.allowsNextDrawableTimeout = YES;
        layer.frame = view.bounds;
        layer.contentsScale = ratio;
        layer.drawableSize = drawableSize;
        auto provider = std::make_shared<ViewportSurfaceProvider>(layer);
        const auto attached = binding.renderer.attachSurface(provider);
        if (not attached) {
            return Error::unexpected(attached.error());
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        [backingLayer addSublayer:layer];
        [CATransaction commit];
        binding.layer = layer;
        binding.window = window;
        binding.provider = std::move(provider);
        binding.handle = *attached;
    } else if (
        not CGRectEqualToRect(binding.layer.frame, view.bounds) ||
        binding.layer.contentsScale != ratio ||
        not CGSizeEqualToSize(binding.layer.drawableSize, drawableSize)
    ) {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        binding.layer.frame = view.bounds;
        binding.layer.contentsScale = ratio;
        binding.layer.drawableSize = drawableSize;
        [CATransaction commit];
    }
    return Opt<Target>{{.handle = *binding.handle, .drawableSize = size}};
}

Result<void> MetalViewportSurface::detach() {
    auto& binding = *m_binding;
    if (not binding.handle) {
        return {};
    }
    if (const auto retired = binding.renderer.detachSurface(*binding.handle); not retired) {
        return retired;
    }
    [binding.layer removeFromSuperlayer];
    binding.handle.reset();
    binding.provider.reset();
    binding.layer = nil;
    binding.window = nil;
    return {};
}

}  // namespace sl::editor
