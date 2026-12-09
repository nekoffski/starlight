# Frame lifecycle

## Host iteration

`Application::pump()` updates the asset system before polling and dispatching
[input](input.md). An asset update error ends the pump before polling.
`Application::draw()` uses the drawable's pixel extent to calculate the camera
aspect ratio and build a request for one view. It returns `zeroDrawableSize`
without submitting for a zero-sized drawable, and `queueFull` if the renderer
reports too many pending frames.
[Application](../../../src/engine/starlight/app/Application.cpp)

## Acceptance

`RendererProxy::submit()` queues an owned request with a render path and waits
on the command reply. On the render thread, the renderer checks queue capacity,
asks the path to prepare a `FramePlan`, then validates and queues the plan.
A successful reply acknowledges acceptance.
[RendererProxy](../../../src/engine/starlight/renderer/RendererProxy.cpp) ·
[Command dispatcher](../../../src/engine/starlight/renderer/executor/RendererCommandDispatcher.cpp) ·
[Renderer](../../../src/engine/starlight/renderer/frontend/Renderer.cpp)

## Recording and completion

The render worker waits for a command when it has no accepted frame to record.
With a pending frame, it checks for commands before trying to record the frame.
After a busy slot, the worker waits on the command queue for up to one
millisecond before retrying. A new command or closing the queue also wakes the
worker. On close the worker drains queued commands and pending frames before
exit.
[Render worker](../../../src/engine/starlight/renderer/executor/RenderExecutor.cpp)

The encoder records the front plan through the
[render graph](render-graph.md). If the next Metal frame slot is busy, the
plan stays at the front for retry. Other recording errors are logged and drop
that plan. On successful recording Metal schedules presentations and commits
the command buffer. The completion handler releases the slot latch for reuse.
[Renderer retry](../../../src/engine/starlight/renderer/frontend/Renderer.cpp) ·
[Metal submission](../../../src/engine/starlight/platform/metal/MetalDevice.cpp)

## Retirement

`flushRenderer()` drains CPU-pending frames, pausing for one millisecond between
attempts when a frame slot is busy. Retirement of surfaces, shaders, primitives,
textures, and samplers also waits for GPU idle before reclaiming
resources. Surface retirement replies after detaching the target, so the host
can release the window provider on its owning thread.
[Retirement code](../../../src/engine/starlight/renderer/frontend/Renderer.cpp) ·
[Retry and lifetime tests](../../../src/engine/tests/renderer/Textures.test.cpp)
