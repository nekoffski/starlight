# Engine invariants

These rules govern the engine's production code, tests, and build targets. The engine builds as one CMake library, so check dependency direction in review even when the code compiles.

## Engine and application boundary

- Keep demo behavior, scene content and controls in the sandbox. Keep authoring workflows and Qt UI in the editor. Both applications use the same engine APIs available to games.
- When an application needs a new engine capability, ask whether another application could use it unchanged without the original caller’s assets, conventions or workflows. Keep the specific behavior in the calling application. For example, the engine can serialize a scene while the editor decides when to prompt for unsaved changes.
- The editor and sandbox depend on the engine. Engine production and test targets must build with both applications disabled. Check source files, headers, include directories, and direct and transitive target dependencies at this boundary.
- Test engine behavior through engine APIs with engine-owned fixtures. Put tests that exercise editor or sandbox behavior with the application that owns it. For example, test a scene save and reload in the engine suite, and test the sandbox's keyboard controls after reload in a sandbox-owned integration test.

## Engine flow

1. **Pump and update on the engine thread.** `Application` wires together windowing, events, assets, and rendering. `Application::pump` polls pending asset work, collects window events, and dispatches them. Game and sandbox code update scene state from the host loop.
2. **Capture a render request.** `Application::draw` supplies the view and camera matrices. `RenderRequestBuilder` reads the scene, resolves asset handles and draw parameters, and produces a `RenderRequest`. The request owns its data or retains immutable shared data. Keep live ECS objects and asset records on the engine thread.
3. **Prepare and admit the frame.** Clients submit through `RendererProxy`. On the render worker, the render path turns the request into a `FramePlan`. `Renderer` validates the plan before adding it to the pending frame queue. An accepted draw means the plan entered that queue. Recording and GPU completion happen later.
4. **Record and submit.** Once a frame slot is available, `DrawListEncoder` and the frame graph resolve frame-local textures and record the passes through the render hardware interface (`renderer/rhi`). The concrete backend owns native resource allocation, command recording, and GPU submission.

## Module boundaries

Each row describes the dependencies its module may use through the named interfaces and data contracts. Keep implementation details private to the module that owns them.

| Module | Responsibility and dependencies |
| --- | --- |
| `core`, `math` | Foundation types, errors, configuration, and math. Keep these usable independently of the higher-level engine modules. |
| `event`, `runtime`, `window` | Event dispatch and runtime utilities build on `core`. The window and input contracts use `core` and `math`. Platform code implements those contracts. |
| `camera` | Builds view data from camera state and math. Input controllers consume the window contract. |
| `geometry` | Owns CPU vertex and index data. Uses foundational types and shared vertex-layout data. GPU allocation belongs to the renderer. |
| `asset` | Owns decoded assets, asset references, and their readiness and retirement. Uses geometry data and submits GPU work through `RendererProxy`, using shared render and upload descriptions. |
| `scene` | Owns live entities and components. References assets and converts scene state to renderer-facing data at `RenderRequestBuilder`. The renderer consumes that data. |
| `renderer` | Owns frame admission, planning, and recording. Consumes render requests and geometry data, and uses `renderer/rhi` for backend operations. |
| `platform` | Owns concrete SDL and graphics backend code. Implements the window and render hardware interfaces and publishes input through the event interface. Keep native SDK objects at this boundary. |
| `app` | Composes the other modules and owns the host-facing lifecycle. Keep application policy and subsystem wiring here. |

## Dependencies inside a module

- **Root code composes its submodules.** A submodule must stay independent of headers directly in its module root. Apply the same rule at every depth, including a submodule's own children. A forward declaration or transitive include still creates a dependency if the child needs the ancestor's type.
- **Use the lowest-level contract that owns the concept.** When two submodules need the same data, place that data at the lowest layer that owns its meaning. Pass it into each submodule from the caller. Keep the shared contract small and independent of the implementations that consume it.
- **Keep renderer contracts distinct from orchestration.** `renderer/core` owns resource handles, descriptions, and layout data. `renderer/rhi` uses those contracts to describe device and recording operations. Frame planning composes lighting, post-processing, and sky work through explicit input and output contracts. Frame graph code stays independent of frame-level and renderer-level orchestration.
- **Keep sibling and cross-module dependencies at the interface.** Use the owning module's documented contract for an interaction. A dependency on a handle, data description, or interface is limited to that contract. Keep callers out of private storage, concrete backends, and orchestration internals.

## State and lifetime across boundaries

- Scene and asset mutations belong on their owning engine thread. Queue render work with owned data or retained immutable snapshots. Earlier requests and validated plans must keep their meaning when the live scene changes.
- Keep persistent resource dependencies explicit in requests and plans. Keep transient graph IDs scoped to their frame plan and resolve them while recording. A pass output becomes readable only after the producer successfully records and stores it.
- Keep queue acceptance, frame recording, and GPU completion distinct. Preserve a plan when a frame slot is busy. Keep resources alive through the work that uses them. On shutdown, retire assets while the renderer can still process releases, then stop rendering before releasing the window.

## When you find a boundary violation

Tell the operator which file or type depends on what, which rule it crosses, and whether it blocks the requested change. Propose a scoped fix or a follow-up entry in [todo.md](../todo.md). If the requested change would add or widen a crossing, pause that part of the change until the operator decides how to proceed. When the operator defers the fix, add or update the TODO with the affected paths, impact, and proposed next step.
