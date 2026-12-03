# Repository knowledge

These knowledge nodes describe the code currently in this repository:

- [Build and setup](../README.md): prerequisites and Makefile workflow.
- [Windows and input](window-input.md): window queries, SDL input handling, typed
  notifications, and polling order.
- [Cameras](camera.md): Euler pose, perspective matrices, fly/orbit controllers, and
  per-view shader parameters.
- [Geometry assets](geometry.md): CPU geometry data/builders, managed uploaded
  geometry, draw sections, upload validation, and safe primitive retirement.
- [Renderer design](renderer-design.md): frame flow, resources, and backend
  boundaries, grounded in the linked implementation.
- [Renderer messaging](renderer-messaging.md): payload ownership, replies,
  resource lifetime, and shutdown behavior in the current command path.
- [Shader pipeline](shader-pipeline.md): compilation, reflection, vertex layout,
  CPU materials, central asset ownership/replacement, and indexed texture/sampler binding.
- [Renderer language](CONTEXT.md): glossary for the implemented renderer concepts.
- [Implementation status](roadmap.md): source-backed renderer and platform
  status. The filename is retained from the earlier roadmap.

## Backlogs

- [Codebase TODOs](codebase-todos.md)
- [Renderer TODOs](renderer-todos.md)

## Shared foundation

[kcore](../external/kcore/README.md) supplies shared utilities through the `kc`
namespace and the `kcore::kcore` CMake target. Starlight links it publicly because
engine headers use its types. [Build configuration](../CMakeLists.txt) adds the
submodule before the engine, and [Conan](../conanfile.py) provides its dependencies.
The submodule tracks `main`; both Starlight and Anchor are consumers.

[`core/Core.hh`](../src/engine/starlight/core/Core.hh) re-exports foundational
types in `sl` and exposes `kc::log` as `sl::log`. Engine callers use `log::info`,
`log::expect`, and the other logging functions through that wrapper. Other shared
utilities use kcore headers and names directly, including filesystem operations,
containers, callbacks, IDs, references, threads, and queues.
`FactoryGuard<Owner>` lets an owner call its validated construction path through
`std::make_shared` or `std::make_unique`. Its private constructor grants access
to the owner.

[`kc::startPipeline()`](../external/kcore/include/kcore/Pipeline.hh) provides
eager, synchronous result composition. `then` chains fallible steps, `transform`
maps values, and `check`/`inspect` preserve values while validating/observing
them. `mapError` and `recover` handle errors. Success steps stop on failure;
exceptions propagate. See [kcore's ownership and forwarding rules](../external/kcore/README.md#result-pipelines).
Shader loading/reload and [Metal parameter binding](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)
use these chains for dependent steps. Asset store updates keep explicit control
flow to attempt independent cleanup after an error.

[`Error` and `Result<T>`](../src/engine/starlight/core/Error.hh) alias kcore's
types. Errors hold `std::error_code`, which distinguishes numeric values by
category. Generic errors use `kc::ErrorCode`; renderer/backend errors use
[`sl::ErrorCode`](../src/engine/starlight/core/ErrorCode.hh) and the
[`starlight` category](../src/engine/starlight/core/Error.cpp). Propagating a
kcore error preserves its category and message. Engine errors are not added to
kcore's enum.

Engine [`Config`](../src/engine/starlight/core/Config.hh),
[`EventLoop`](../src/engine/starlight/runtime/EventLoop.cpp), and the
[`event system`](../src/engine/starlight/event/EventSystem.hh) remain in Starlight.
EventLoop uses `kc::Thread` and stops and joins its worker in its destructor before
destroying scheduled calls or their mutex. The renderer executor also closes its
queue and joins its worker before teardown. Profiling uses
`KCORE_ENABLE_PROFILING`, which kcore exports to consumers when enabled.

[`Application`](../src/engine/starlight/app/Application.hh) owns the event,
rendering, and asset systems for a host-driven application. `openWindow()`
creates one renderable window and returns access to the window and its target.
Call `pump(window)` on the main thread to publish asset updates, poll native
events, and dispatch them. The host submits frames with the application's
[`draw(renderWindow, scene, camera, options)`](../src/engine/starlight/app/Application.cpp)
operation or renderer proxy. The single-view operation builds a request using
the supplied window's drawable size and reports acceptance, a zero-sized
drawable, or a full frame queue. The host chooses how to pace retries and
handles other submission errors. Release host-owned asset references
before destroying the application so its asset system can retire GPU resources
while the renderer still runs.

## Maintaining knowledge nodes

Do not create ADRs (Architecture Decision Records). Update documentation inside
`/docs` as development changes the implementation. Ideas, design descriptions,
and code interface notes must reflect the repository's actual code, rather than
drive development from speculative design.

Read the implementation and callers, then update the affected node in the same
change. Link claims to source files. Remove or correct stale descriptions; do
not add features, interfaces, guarantees, or rationale that the code does not
support. A declaration, TODO, or empty stub is not evidence of working support.
If a fact cannot be verified, omit it and report the uncertainty instead.
