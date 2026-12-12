# Engine boundaries

Refactor within the agreed scope when the dependency boundaries and
caller-visible guarantees below are preserved. Discuss a change with the
operator if it moves a responsibility across a boundary or changes a guarantee.
The linked code shows how the engine implements these boundaries today.

## Module responsibilities

| Module | Responsibility and boundary |
| --- | --- |
| `app/` | Coordinates the host loop, windows, asset updates, and frame submission. [Application](../../src/engine/starlight/app/Application.cpp) |
| `window/` | Exposes window operations, input queries, and typed window/input events. Native SDL state belongs in the platform adapter. [Window](../../src/engine/starlight/window/Window.hh) · [Window events](../../src/engine/starlight/window/WindowEvents.hh) |
| `event/` and `runtime/` | Provide event delivery and scheduled work. Generic event delivery stays independent of window and input payloads. [Event system](../../src/engine/starlight/event/EventSystem.hh) · [Event loop](../../src/engine/starlight/runtime/EventLoop.hh) |
| `core/`, `math/`, and `geometry/` | Provide foundation types, math values, and CPU geometry data. Geometry can be built independently of asset storage and a graphics device. [Core](../../src/engine/starlight/core/Core.hh) · [Camera matrices](../../src/engine/starlight/math/CameraMatrices.hh) · [Geometry data](../../src/engine/starlight/geometry/GeometryData.hh) |
| `camera/` | Provides camera matrices and controllers. Input policy belongs to controllers. The renderer receives matrix values. [Camera](../../src/engine/starlight/camera/Camera.hh) · [Fly controller](../../src/engine/starlight/camera/FlyCameraController.cpp) |
| `asset/` | Loads and owns engine assets, publishes resource handles, and coordinates release with the renderer. [Asset system](../../src/engine/starlight/asset/AssetSystem.hh) |
| `scene/` | Holds scene entities and assembles render requests from their state and asset references. [Scene](../../src/engine/starlight/scene/Scene.hh) · [Request builder](../../src/engine/starlight/scene/RenderRequestBuilder.cpp) |
| `renderer/` | Accepts render requests, prepares and records frames, and retires GPU resources safely. It stays independent of `asset/` and `scene/`. [Render request](../../src/engine/starlight/renderer/frame/RenderRequest.hh) · [Renderer](../../src/engine/starlight/renderer/Renderer.cpp) |
| `platform/` | Owns SDL and graphics backend integration. The SDL window supplies the RHI surface-provider interface alongside the engine's window interface. Native objects, bindings, uploads, and synchronization stay in the platform implementations. [SDL window](../../src/engine/starlight/platform/sdl/SDLWindow.hh) · [Surface provider](../../src/engine/starlight/renderer/rhi/RenderSurfaceProvider.hh) · [Render device](../../src/engine/starlight/renderer/rhi/RenderDevice.hh) · [Platform selection](../../src/engine/starlight/platform/Platform.cpp) |

Renderer root files compose the worker, frame handling, and resource
ownership. Within `renderer/`, include dependencies between the root and a
submodule point from the root to the submodule. Place types shared by
submodules with the submodule that owns them.

## Guarantees that cross boundaries

- **Window lifetime and input.** Use window operations on the main thread.
  Held-state queries and transition notifications are distinct. A callback can
  request a close. Actual teardown happens after dispatch returns.
  [Application](../../src/engine/starlight/app/Application.cpp) ·
  [Window tests](../../src/engine/tests/window/Window.test.cpp)
- **Scene and asset ownership.** A render request captures the CPU data needed
  by the renderer and carries non-owning GPU handles. Keep the asset owners
  through acceptance. A failed asset replacement leaves the previous published
  resource usable. Asset shutdown needs a live renderer to retire resources.
  [Request builder](../../src/engine/starlight/scene/RenderRequestBuilder.cpp) ·
  [Asset lifecycle tests](../../src/engine/tests/asset/AssetSystem.test.cpp)
- **Frame acceptance and retirement.** Accepting a frame means the renderer has
  taken responsibility for it. Recording and GPU completion happen separately.
  Releasing a resource must preserve accepted frames, including work still
  queued on the CPU and work already on the GPU.
  [Renderer lifetime tests](../../src/engine/tests/renderer/Textures.test.cpp)
- **Shader inputs.** A frame declares every sampled texture and sampler it may
  access, including GPU-selected candidates. The CPU and shader must agree on
  parameter layout, and the renderer validates the required inputs at acceptance.
  [Render request](../../src/engine/starlight/renderer/frame/RenderRequest.hh) ·
  [Shader validation](../../src/engine/starlight/renderer/frame/FramePlanValidator.cpp)
