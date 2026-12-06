# 1. Engine boundaries

Starlight is a C++ engine library. The host provides the loop and owns the
scene and camera. The engine converts their state into requests, records
those requests on a render thread, and hands native commands to the GPU.

<figure>
  <img src="../figures/engine-components.svg" alt="Selected engine dependencies. Application uses the SDL window, request builder, asset system, and renderer. The builder reads the scene and produces renderer request data. The asset system uses renderer commands. Both the SDL window and renderer depend on the RHI. Metal supplies the device implementation.">
  <figcaption><strong>Figure 1.1</strong> Selected engine dependencies. SDL supplies a surface provider and Metal supplies a render device through the render hardware interface (RHI).</figcaption>
</figure>

## 1.1 Where state lives

| State | Owner and boundary |
| --- | --- |
| Window and native input | SDL holds native state. Its adapter implements held-state queries and translates transitions into typed events. |
| Scene, camera, and assets | The engine thread edits scene components and publishes assets. A draw captures the state it needs by value. |
| Accepted frame plans | The render thread owns the pending queue. It validates requests before accepting them and records passes from the queue. |
| Native objects and in-flight frames | Metal owns the device resources and command buffers. Frame slots remain occupied until completion. |

[Application](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/app/Application.cpp) ·
[Render request](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/RenderRequest.hh) ·
[Render device interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/rhi/RenderDevice.hh)

<section class="page-start">

## 1.2 Foundation and runtime

Core types reuse kcore for bytes, tagged values, paths, logging, and generic
errors. Engine-specific errors have their own category, so a caller can
distinguish conditions such as an asset still pending or a full frame queue from
an invalid argument. Frame descriptions and math types carry CPU values across
the higher-level modules.

The runtime's `EventLoop` schedules polling calls on its own worker. It is
separate from `Application::pump()`, which updates assets and delivers window
events on the main thread. The renderer has a third mechanism, a command queue
drained by `RenderExecutor`. Each mechanism has its own completion semantics.

[Configuration](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/core/Config.hh) ·
[Errors](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/core/Error.hh) ·
[Event loop](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/runtime/EventLoop.cpp) ·
[Event-loop tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/runtime/EventLoop.test.cpp)

## 1.3 Backend boundary

The renderer uses the RHI's `RenderDevice` to create resources and uses the
recorder and encoder interfaces to record passes. Metal resolves native
objects, binds resources, and handles GPU synchronization.

On Metal builds, `SDLWindow` names `SDLMetalWindow`. It implements
`Window` through `SDLWindowBase` and the RHI surface-provider contract
through `MetalRenderSurfaceProvider`. The application passes the same
window object to the renderer as a `RenderSurfaceProvider`. The Metal
resource pool checks the provider type and obtains the `CA::MetalLayer`
through `getLayer()`.

<figure>
  <img src="../figures/window-surface-interfaces.svg" alt="UML class diagram. SDLMetalWindow inherits SDLWindowBase and MetalRenderSurfaceProvider. SDLWindowBase inherits Window, and MetalRenderSurfaceProvider inherits the RHI RenderSurfaceProvider.">
  <figcaption><strong>Figure 1.2</strong> The Metal window has two interfaces. The host uses <code>Window</code> for input and drawable size. The backend uses <code>MetalRenderSurfaceProvider</code> for its native layer.</figcaption>
</figure>

Metal is the implemented device. The Vulkan build selects a window with a
placeholder Vulkan surface provider, and its device selector returns null.
The shader build can produce SPIR-V separately.

[SDL window types](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/sdl/SDLWindow.hh) ·
[RHI provider](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/rhi/RenderSurfaceProvider.hh) ·
[Metal surface attachment](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalResourcePool.cpp) ·
[Platform selection](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/Platform.cpp)

</section>
