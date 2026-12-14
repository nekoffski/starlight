#include "starlight/app/Application.hh"

#include <gtest/gtest.h>

#include <utility>

#include "starlight/camera/EulerCamera.hh"
#include "starlight/platform/metal/Metal.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/scene/Scene.hh"
#include "starlight/window/Window.hh"

namespace {

using namespace sl;

struct PollEvent {};

class PollingWindow final : public Window {
   public:
    explicit PollingWindow(EventBus bus, const SamplerRef& sampler)
        : m_bus(std::move(bus)), m_sampler(sampler) {}

    Vec2u drawable{1, 1};

    void pollEvents() override {
        EXPECT_TRUE(m_sampler.handle());
        m_bus.post<PollEvent>();
    }

    WindowId id() const override { return WindowId{1}; }
    bool isPressed(Key) const override { return false; }
    bool isPressed(MouseButton) const override { return false; }
    bool isFocused() const override { return true; }
    Vec2u drawableSize() const override { return drawable; }
    Vec2f mousePosition() const override { return {0.0f, 0.0f}; }

   private:
    EventBus m_bus;
    const SamplerRef& m_sampler;
};

TEST(Application, PublishesAssetsBeforePollingAndDispatchesThePolledEvents) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    if (not NS::TransferPtr(MTL::CreateSystemDefaultDevice())) {
        GTEST_SKIP() << "A Metal device is required";
    }

    Application app{Config{}};
    const auto sampler = app.assets().createSampler({});
    ASSERT_TRUE(sampler);
    ASSERT_TRUE(app.renderer().flushPendingFrames());
    EXPECT_FALSE(sampler->handle());

    PollingWindow window{app.createEventBus(), *sampler};
    int events = 0;
    auto bus = app.createEventBus();
    bus.on<PollEvent>([&](const PollEvent&) { ++events; });

    ASSERT_TRUE(app.pump(window));
    EXPECT_EQ(events, 1);
}

TEST(Application, RejectsClosingDuringDispatch) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    if (not NS::TransferPtr(MTL::CreateSystemDefaultDevice())) {
        GTEST_SKIP() << "A Metal device is required";
    }

    Application app{Config{}};
    const auto sampler = app.assets().createSampler({});
    ASSERT_TRUE(sampler);
    ASSERT_TRUE(app.renderer().flushPendingFrames());
    PollingWindow window{app.createEventBus(), *sampler};

    auto bus = app.createEventBus();
    bool handled = false;
    bus.on<PollEvent>([&](const PollEvent&) {
        handled = true;
        const auto r = app.closeWindow();
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
    });

    ASSERT_TRUE(app.pump(window));
    EXPECT_TRUE(handled);
    EXPECT_TRUE(app.closeWindow());
}

TEST(Application, UsesTheSuppliedWindowSizeAndTargetForDrawing) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    if (not NS::TransferPtr(MTL::CreateSystemDefaultDevice())) {
        GTEST_SKIP() << "A Metal device is required";
    }

    Application app{Config{}};
    const auto sampler = app.assets().createSampler({});
    ASSERT_TRUE(sampler);
    PollingWindow window{app.createEventBus(), *sampler};
    const RenderWindow renderWindow{window, SurfaceHandle{}};
    const Scene scene;
    const EulerCamera camera;
    auto path = ForwardRenderPathBuilder{}.useToneMapping({}).build();
    ASSERT_TRUE(path) << path.error().message();
    const DrawOptions hdr{
        .path = std::make_shared<const ForwardRenderPath>(std::move(*path))
    };

    for (const auto size : {Vec2u{0, 1}, Vec2u{1, 0}}) {
        window.drawable = size;
        for (const auto& options : {DrawOptions{}, hdr}) {
            const auto draw = app.draw(renderWindow, scene, camera, options);
            ASSERT_TRUE(draw);
            EXPECT_EQ(*draw, DrawOutcome::zeroDrawableSize);
            const auto externalDraw =
                app.draw(renderWindow.target, size, scene, camera, options);
            ASSERT_TRUE(externalDraw);
            EXPECT_EQ(*externalDraw, *draw);
        }
    }

    window.drawable = {16, 9};
    const auto draw = app.draw(renderWindow, scene, camera);
    ASSERT_FALSE(draw);
    EXPECT_EQ(draw.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(draw.error().message(), "Invalid view surface");

    const auto hdrDraw = app.draw(renderWindow, scene, camera, hdr);
    ASSERT_FALSE(hdrDraw);
    EXPECT_EQ(hdrDraw.error().message(), "Invalid required frame drawable");

    const auto externalDraw =
        app.draw(renderWindow.target, window.drawable, scene, camera);
    ASSERT_FALSE(externalDraw);
    EXPECT_EQ(externalDraw.error().code(), draw.error().code());
    EXPECT_EQ(externalDraw.error().message(), draw.error().message());
}

}  // namespace
