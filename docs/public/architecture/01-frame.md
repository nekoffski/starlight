# 1. How a frame reaches the screen

A frame begins with the host's scene and camera. Follow that state through
request capture, render-thread acceptance, and the Metal command buffer.

Metal is the implemented rendering backend. The Vulkan device branch is a
stub. Shader compilation to SPIR-V is available separately.
[Platform selection](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/Platform.cpp)

## 1.1 Capture the scene for one view

A drawable is the image the graphics backend renders into for presentation.
`Application::draw()` uses the window's drawable size in pixels to calculate
the camera aspect ratio. A zero width or height ends the draw before submission.

`RenderRequestBuilder` converts scene instances into draw items. An item
names a shader and its uploaded primitives. It carries the parameter bytes,
textures, and samplers that the draw may use. The view names the render
surface and owns a snapshot of its camera matrices.

For a model node, the builder computes `parentToWorld * localToParent`.
Root nodes use the instance transform in place of a parent's world matrix.

The request owns its CPU payload. Its GPU handles refer to resources already
published by the asset system. Asset owners stay alive through acceptance.
The [request builder](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/RenderRequestBuilder.cpp)
shows where that data is captured.

## 1.2 Accept a frame plan

`RendererProxy::submit()` queues a command and waits for its reply. The render
thread checks capacity, asks the render path to prepare a `FramePlan`, then
validates and queues the plan. The plan holds ordered passes and draw batches.
A pass names its attachments and shared inputs. A batch selects draw items
and their depth state.

An accepted reply means the renderer queued the plan. A failure during
preparation or validation reaches the submit caller. A later recording error
is logged on the render thread.
[Proxy](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/RendererProxy.cpp) ·
[Renderer](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/Renderer.cpp)

<section class="page-start">

## 1.3 Record and submit the passes

The render thread takes the front plan from the queue. Metal acquires a
frame slot, which holds temporary resources until the GPU finishes with
them. The draw encoder records the passes in order. Metal schedules
presentation and commits the command buffer. The completion handler releases
the slot.

<figure>
  <img src="../figures/frame-flow.svg" alt="UML sequence diagram. The host queues RendererSubmit and receives an acceptance reply. The render thread records a frame through MetalDevice, which commits the command buffer. GPU completion releases the frame slot.">
  <figcaption><strong>Figure 1.1</strong> A successful frame on Metal. The render thread resolves the acceptance reply before it attempts recording. GPU completion releases the slot through a separate callback.</figcaption>
</figure>

| Recording condition | What happens |
| --- | --- |
| Metal slot busy | The plan stays at the front for another tick. |
| HDR drawable gone or resized | The encoder drops the frame before acquiring its frame-local textures. |
| Recording error | The renderer logs the error and drops that plan. |

## 1.4 Retire resources after their last use

Work can hold a texture handle while it waits on the CPU or runs on the GPU.
The current retirement path drains pending frames and waits for GPU idle
before freeing resources. `flushRenderer()` by itself drains the CPU queue.
[Metal submission](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalDevice.cpp) ·
[Frame lifecycle notes](https://github.com/nekoffski/starlight/blob/main/docs/internal/engine/frame-lifecycle.md)

</section>
