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

`RendererProxy::submit()` copies the caller's request into a command with its
render path and waits for the reply. The dispatcher moves the request into the
renderer. After checking queue capacity, the renderer moves the request into
the path for preparation. `FramePlanValidator` checks the resulting plan's
attachments, dependencies, and shader inputs. Each pass owns its ordered
draw list references and the depth state for each list. The references keep
shared lists alive while the accepted frame waits for a slot. The renderer
queues the `FramePlan` before replying with success.
[RendererProxy](../../../src/engine/starlight/renderer/RendererProxy.cpp) ·
[Command dispatcher](../../../src/engine/starlight/renderer/RendererCommandDispatcher.cpp) ·
[Frame validation](../../../src/engine/starlight/renderer/frame/FramePlanValidator.cpp) ·
[Renderer](../../../src/engine/starlight/renderer/Renderer.cpp)

## Recording and completion

The render worker waits for a command when it has no accepted frame to record.
With a pending frame, it checks for commands before trying to record the frame.
After a busy slot, the worker waits on the command queue for up to one
millisecond before retrying. A new command or closing the queue also wakes the
worker. On close the worker drains queued commands and pending frames before
exit.
[Render worker](../../../src/engine/starlight/renderer/RenderExecutor.cpp)

The encoder records the front plan through the
[render graph](render-graph.md). If the next Metal frame slot is busy, the
plan stays at the front for retry. Other recording errors are logged and drop
that plan. On successful recording Metal schedules presentations and commits
the command buffer. The completion handler releases the slot latch for reuse.
[Renderer retry](../../../src/engine/starlight/renderer/Renderer.cpp) ·
[Metal submission](../../../src/engine/starlight/platform/metal/MetalDevice.cpp)

## Retirement

`flushPendingFrames()` drains CPU-pending frames, pausing for one millisecond
between attempts when a frame slot is busy. Resource release requests, such as
`requestTextureRelease()`, acknowledge queueing. The render worker drains
pending frames and calls `waitIdle()` before releasing the resource.
`detachSurface()` waits for the worker to detach the surface, then the host
can release the window provider on its owning thread.
[Retirement code](../../../src/engine/starlight/renderer/Renderer.cpp) ·
[Retry and lifetime tests](../../../src/engine/tests/renderer/Renderer.test.cpp)
