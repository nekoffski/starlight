# 8. How a frame reaches the screen

A frame begins with the host's scene and camera. Follow that state through
request capture, render-thread acceptance, and the Metal command buffer.

## 8.1 Capture the scene for one view

A drawable is the image the graphics backend renders into for presentation.
`Application::draw()` uses the window's drawable size in pixels to calculate
the camera aspect ratio. A zero width or height ends the draw before submission.

`RenderRequestBuilder` converts scene instances into draw groups. A
`DrawGroup` holds primitives that use the same shader, parameter bytes,
textures, and samplers. Each `PrimitiveDraw` selects an uploaded primitive
and an optional index range. The view names the render surface and owns
a snapshot of its camera matrices.

For a model node, the builder computes `parentToWorld * localToParent`.
Root nodes use the instance transform in place of a parent's world matrix.
The builder derives the normal transform from the inverse transpose of the
model's linear part. A non-finite composition or an invalid normal transform
fails during request building. Each mesh part supplies a primitive and the
material's resolved shader and bindings.

The request owns its CPU payload. The scene builder gets GPU handles from
published asset references. Other callers can submit renderer-native handles. Asset owners stay alive through acceptance.
The [request builder](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/RenderRequestBuilder.cpp)
shows where that data is captured.

## 8.2 Accept a frame plan

`RendererProxy::submit()` queues a command and waits for its reply. The render
thread checks capacity, asks the render path to prepare a `FramePlan`, then
validates and queues the plan. Each pass names its attachments and shared
inputs. Its ordered `PassDrawList` entries pair a shared `DrawGroupList`
with the depth state for that pass. The list owns immutable draw groups,
so several passes can reuse it while an accepted frame waits for recording.
Application drawing reports a full queue as `DrawOutcome::queueFull`, so the
host can decide when to try another frame.

An accepted reply means the renderer queued the plan. A failure during
preparation or validation reaches the submit caller. A later recording error
is logged on the render thread. The executor blocks for commands when no
frames are pending. A busy frame slot uses a bounded wait that also wakes
for new commands.
[Proxy](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/RendererProxy.cpp) ·
[Renderer](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/Renderer.cpp) ·
[Render executor](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/RenderExecutor.cpp)

<section class="page-start">

## 8.3 Record and submit the passes

The render thread takes the front plan from the queue. Metal acquires a
frame slot, which holds temporary resources until the GPU finishes with
them. The draw encoder records the passes in order. Metal schedules
presentation and commits the command buffer. The completion handler releases
the slot.

<figure>
  <img src="../figures/frame-flow.svg" alt="UML sequence diagram. The host queues RendererSubmit and receives an acceptance reply. The render thread records a frame through MetalDevice, which commits the command buffer. GPU completion releases the frame slot.">
  <figcaption><strong>Figure 8.1</strong> A successful frame on Metal. The render thread resolves the acceptance reply before it attempts recording. GPU completion releases the slot through a separate callback.</figcaption>
</figure>

| Recording condition | What happens |
| --- | --- |
| Metal slot busy | The plan stays at the front for another tick. |
| HDR drawable gone or resized | The encoder returns success without recording passes or acquiring frame-local textures. |
| Recording error | The renderer logs the error and drops that plan. |

## 8.4 Retire resources after their last use

Work can hold a texture handle while it waits on the CPU or runs on the GPU.
The retirement sequence is shown in Figure 5.1. `flushPendingFrames()` drains
pending plans on the CPU. GPU completion is a separate boundary.
[Metal submission](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalDevice.cpp) ·
[Drawable preflight](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/DrawListEncoder.cpp) ·
[Frame lifecycle notes](https://github.com/nekoffski/starlight/blob/main/docs/internal/engine/frame-lifecycle.md)

</section>
