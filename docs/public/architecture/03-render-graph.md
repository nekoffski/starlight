# 3. Render graph

The graph turns the frame plan into recorded passes. Each pass names its
attachments and any earlier output it reads. Draw batches share the pass's
attachments but can select different depth states.

## 3.1 Attachments and depth state

A pass can target a surface or a texture. Its attachment description controls
format, load, clear, and store operations. Depth comparison and writes belong
to the draw batch. The stock opaque batch uses `less` comparison and writes
depth. The surface depth buffer is cleared to 1 before drawing.

`SurfaceDepth` pairs depth with one surface color attachment. A depth-only
pass can use a 2D depth texture or a cube face. The recorder resolves the
actual color and depth formats before the encoder binds a pipeline. The
pipeline cache distinguishes those formats, shader, vertex layout, and
depth state. Metal draws support one color attachment at slot zero.
[Pass types](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/rhi/RenderPass.hh) ·
[Draw encoding](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/DrawListEncoder.cpp)

## 3.2 Read an earlier output

`FrameColorId` and `FrameDepthId` index descriptions in the frame plan.
The graph resolves a writer's ID to a texture during recording. Later
passes receive its table index through a named shader block.

| Output | Condition for sampling |
| --- | --- |
| Frame color | Its single writer ran earlier and stored the output. |
| 2D depth | Its most recent writer ran earlier and stored depth. |
| Cube depth | All six faces stored successfully in this recording. |

The graph rejects a read of an active attachment. It also rejects a required
read when its producer was skipped. The Metal backend can reuse textures in a
completed frame slot. A reused allocation becomes readable only after the
current recording stores its output.
[Graph validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/RenderGraph.cpp) ·
[Metal frame textures](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalFrameTextures.cpp)

## 3.3 Present a surface

The Metal recorder acquires a drawable when a pass needs it. Later passes
in the same frame can reuse it. Presentation is scheduled for a drawable
whose last successful surface pass stores color. The direct forward path
can skip an unavailable surface. The HDR path checks its required drawable
extent before its graph acquires textures.
[Metal pass recorder](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)
