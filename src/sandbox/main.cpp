#include <algorithm>
#include <kcore/Unwrap.hh>
#include <kcore/io/FileSystem.hh>

#include "starlight/asset/AssetSystem.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/asset/Model.hh"
#include "starlight/asset/Texture.hh"
#include "starlight/camera/OrbitCameraController.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Time.hh"
#include "starlight/event/EventSystem.hh"
#include "starlight/event/Events.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/math/Math.hh"
#include "starlight/platform/Platform.hh"
#include "starlight/platform/sdl/SDLWindow.hh"
#include "starlight/renderer/RenderingSystem.hh"
#include "starlight/scene/RenderRequestBuilder.hh"
#include "starlight/scene/Scene.hh"
#include "starlight/window/WindowEvents.hh"

using namespace sl;

int main() {
    Config cfg;

    log::init({
        .level = cfg.log.level,
        .formatPattern = "%^[%d-%m-%Y %T] [Th: %t] %-7l [starlight]: %v %$",
    });
    log::info("Hello world! {}", kc::Path::cwd().str());

    Platform::logInfo();
    EventSystem es;

    auto window = std::make_shared<SDLWindow>(cfg, es.createBus());
    RenderingSystem rs{cfg};
    AssetSystem as{cfg, rs.createRendererProxy()};

    auto proxy = rs.createRendererProxy();
    auto mainBus = es.createBus();
    const auto target = kc::unwrap(proxy.createRenderTarget(window));

    std::atomic_bool running{true};

    mainBus.on<QuitRequestedEvent>([&](const auto& event) {
        log::info("Quit requested: {}", event.reason);
        running = false;
    });

    mainBus.on<WindowResizedEvent>([&](const auto& event) {
        log::info("Window resized: {}x{}", event.width, event.height);
    });

    const auto litShader = kc::unwrap(as.loadShader("shaders/simple.metallib"));
    const auto unlitShader =
        kc::unwrap(as.loadShader("shaders/unlit.metallib"));

    const auto cubeData = ProceduralGeometry::cube();
    const auto geometry = kc::unwrap(as.createGeometry(cubeData));

    const auto checkerboard = kc::unwrap(makeCheckerboard(64, 8));
    const auto texture = kc::unwrap(as.createTexture(checkerboard));
    const auto sampler = kc::unwrap(as.createSampler({}));

    kc::unwrap(as.waitForPending());
    const auto warmMaterial = kc::unwrap(
        MaterialBuilder{litShader}
            .withBaseColorTexture(texture, sampler)
            .withBaseColor({1.0f, 0.30f, 0.15f, 1.0f})
            .build()
    );
    const auto coolMaterial = kc::unwrap(
        MaterialBuilder{unlitShader}
            .withBaseColorTexture(texture, sampler)
            .withBaseColor({0.15f, 0.55f, 1.0f, 1.0f})
            .build()
    );
    const auto warmMesh = kc::unwrap(
        Mesh::create({{.geometry = geometry, .material = warmMaterial}})
    );
    const auto coolMesh = kc::unwrap(
        Mesh::create({{.geometry = geometry, .material = coolMaterial}})
    );
    const auto warmCube =
        kc::unwrap(Model::create({{.name = "warm cube", .mesh = warmMesh}}));
    const auto coolCube =
        kc::unwrap(Model::create({{.name = "cool cube", .mesh = coolMesh}}));

    Scene scene;
    const auto cubeEntity = kc::unwrap(scene.addModel(warmCube));
    kc::unwrap(scene.addModel(
        coolCube, glm::translate(Mat4f{1.0f}, Vec3f{0.65f, 0.15f, -0.5f})
    ));

    constexpr f32 wheelScaleStep = 0.05f;
    f32 geometryScale = 1.0f;
    f32 angle = 0.0f;
    bool rotating = true;
    EulerCamera camera;
    OrbitCameraController cameraController;
    kc::unwrap(camera.setPose({.position = Vec3f{0.0f, 0.0f, 3.0f}}));

    mainBus.on<KeyPressedEvent>([&](const auto& event) {
        if (event.window == window->id() && event.key == Key::escape &&
            not event.repeat) {
            running = false;
        }
    });
    mainBus.on<MouseButtonPressedEvent>([&](const auto& event) {
        if (event.window == window->id() && event.button == MouseButton::left) {
            rotating = not rotating;
        }
    });
    mainBus.on<MouseWheelEvent>([&](const auto& event) {
        if (event.window == window->id()) {
            geometryScale = std::clamp(
                geometryScale + event.delta.y * wheelScaleStep, 0.1f, 1.5f
            );
        }
    });

    auto previousUpdate = Clock::now();
    const auto directionToLight = glm::normalize(Vec3f{0.4f, 0.8f, 1.0f});
    const auto light = ShaderParameterBlock::fromValue(
        "light", Vec4f{directionToLight, 0.75f}
    );
    while (running) {
        kc::unwrap(as.update());
        window->pollEvents();
        es.dispatch();

        if (not running) {
            break;
        }
        const auto now = Clock::now();
        const auto deltaTime =
            std::chrono::duration<f32>(now - previousUpdate).count();
        previousUpdate = now;
        kc::unwrap(cameraController.update(camera, *window, deltaTime));
        if (rotating) {
            angle += deltaTime;
        }
        const auto size = window->drawableSize();
        if (size.x == 0 || size.y == 0) {
            std::this_thread::sleep_for(50ms);
            continue;
        }
        const auto matrices =
            kc::unwrap(camera.matrices(f32(size.x) / f32(size.y)));
        RenderRequestBuilder requestBuilder;
        requestBuilder
            .addView({
                .target = target,
                .parameters =
                    {ShaderParameterBlock::fromValue("view", matrices), light},
            })
            .setClearColor({0.2f, 0.2f, 0.6f, 1.0f});
        auto modelToWorld =
            glm::translate(Mat4f{1.0f}, Vec3f{-0.65f, 0.0f, 0.0f});
        modelToWorld = glm::rotate(
            modelToWorld, angle, glm::normalize(Vec3f{0.5f, 1.0f, 0.25f})
        );
        modelToWorld = glm::scale(modelToWorld, Vec3f{geometryScale});
        kc::unwrap(scene.setTransform(cubeEntity, modelToWorld));
        requestBuilder.addScene(scene);

        const auto request = kc::unwrap(requestBuilder.build());
        const auto r = proxy.submit(request);
        if (not r) {
            if (r.error().code() == ErrorCode::tooManyFrameRequests) {
                log::debug(
                    "Too many frame requests, waiting for renderer to catch "
                    "up..."
                );
                std::this_thread::sleep_for(50ms);
            } else {
                log::error("Failed to submit render request: {}", r.error());
                break;
            }
        }
    }

    return 0;
}
