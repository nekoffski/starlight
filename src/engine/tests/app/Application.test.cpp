#include "starlight/app/Application.hh"

#include <gtest/gtest.h>

#include <utility>

#include "starlight/platform/metal/Metal.hh"
#include "starlight/window/Window.hh"

namespace {

using namespace sl;

struct PollEvent {};

class PollingWindow final : public Window {
   public:
    explicit PollingWindow(EventBus bus, const SamplerRef& sampler)
        : m_bus(std::move(bus)), m_sampler(sampler) {}

    void pollEvents() override {
        EXPECT_TRUE(m_sampler.handle());
        m_bus.post<PollEvent>();
    }

    WindowId id() const override { return WindowId{1}; }
    bool isPressed(Key) const override { return false; }
    bool isPressed(MouseButton) const override { return false; }
    bool isFocused() const override { return true; }
    Vec2u drawableSize() const override { return {1, 1}; }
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
    ASSERT_TRUE(app.renderer().flushRenderer());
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
    ASSERT_TRUE(app.renderer().flushRenderer());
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

}  // namespace
