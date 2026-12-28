#pragma once

#include <kcore/Concepts.hh>
#include <kcore/Unwrap.hh>
#include <thread>

#include "starlight/app/Application.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Time.hh"
#include "starlight/event/Events.hh"
#include "starlight/platform/Platform.hh"
#include "starlight/window/WindowEvents.hh"

namespace sl::sandbox {

class DemoRunner : public kc::StaticClass {
   public:
    template <typename Demo>
    static int run(const Config& config = {}) {
        return runWithWindow(
            [](Application& app, const RenderWindow& renderWindow) {
                Demo demo{app, renderWindow.window.id()};
                return loop(app, renderWindow, demo);
            },
            config
        );
    }

    static int runWithWindow(auto runDemo, const Config& config = {}) {
        log::init({
            .level = config.log.level,
            .formatPattern = "%^[%d-%m-%Y %T] [Th: %t] %-7l [starlight]: %v %$",
        });
        log::info("Hello world! {}", kc::Path::cwd().str());
        Platform::logInfo();

        Application app{config};
        const auto renderWindow = kc::unwrap(app.openWindow());
        return runDemo(app, renderWindow);
    }

    static int loop(
        Application& app, const RenderWindow& renderWindow, auto& demo
    ) {
        auto& window = renderWindow.window;
        const auto windowId = window.id();
        bool running = true;
        auto events = app.createEventBus();
        events.on<QuitRequestedEvent>([&](const auto& event) {
            log::info("Quit requested: {}", event.reason);
            running = false;
        });
        events.on<WindowResizedEvent>([](const auto& event) {
            log::info("Window resized: {}x{}", event.width, event.height);
        });
        events.on<WindowCloseRequestedEvent>([&](const auto& event) {
            if (event.window == windowId) {
                running = false;
            }
        });
        events.on<KeyPressedEvent>([&](const auto& event) {
            if (event.window == windowId && event.key == Key::escape &&
                not event.repeat) {
                running = false;
            }
        });

        auto previousUpdate = Clock::now();
        while (running) {
            kc::unwrap(app.pump(window));
            if (not running) {
                break;
            }

            const auto now = Clock::now();
            const auto deltaTime =
                std::chrono::duration<f32>(now - previousUpdate).count();
            previousUpdate = now;
            kc::unwrap(demo.update(window, deltaTime));

            const auto outcome = demo.draw(app, renderWindow);
            if (not outcome) {
                log::error("Failed to draw scene: {}", outcome.error());
                return 1;
            }
            if (*outcome != DrawOutcome::accepted) {
                std::this_thread::sleep_for(50ms);
            }
        }

        return 0;
    }
};

}  // namespace sl::sandbox
