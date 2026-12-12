# 9. Render graph

The graph records passes in frame-plan order. Each pass names its attachments
and any earlier outputs it reads. Each draw list entry selects its depth
state and uses the pass's resolved attachments.

## 9.1 Attachments and depth state

A pass can target a surface or a texture. Its attachment description controls
format, load, clear, and store operations. Depth comparison and writes belong
to each draw list entry in the pass. The stock opaque list uses `less`
comparison and writes depth. The surface depth buffer is cleared to 1 before drawing.

The optional `PassDepth` attachment selects `WindowDepth` for the surface
color attachment, `Depth2D` for a frame texture ID, or `CubeFaceDepth` for
a frame texture ID and face. A depth-only pass uses either texture form. The recorder resolves the
actual color and depth formats before the encoder binds a pipeline. The
pipeline cache distinguishes those formats, shader, vertex layout, and
depth state. Metal draws support one color attachment at slot zero.
[Pass declarations](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/graph/FramePass.hh) ·
[Draw encoding](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/DrawListEncoder.cpp)

## 9.2 Read an earlier output

`FrameColorId` and `FrameDepthId` index descriptions in the frame plan.
The graph resolves a writer's ID to a texture during recording. Later
passes receive its table index through a named shader block.

| Output | Condition for sampling |
| --- | --- |
| Frame color | Its single writer ran earlier and stored the output. |
| 2D depth | Its single writer ran earlier and stored depth. |
| Cube depth | All six faces stored successfully in this recording. |

A frame-local ID is a plan index. It does not name a permanent GPU resource
or imply that texture memory from an earlier frame is readable. Metal may
reuse an allocation in a completed frame slot. The graph tracks the successful
stores for this recording independently of that allocation.
[Graph validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/graph/FramePassValidation.cpp) ·
[Metal frame textures](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalFrameTextures.cpp)

<section class="page-start">

## 9.3 Validate declarations and actual stores

<figure>
  <img src="../figures/attachment-read.svg" alt="UML activity diagram. A color read requires a different attachment and an earlier writer that stored the color. A 2D depth read requires a different depth target and an earlier storing writer. A cube depth read requires all six stored faces and rejects writing any face of that cube. A valid read supplies the texture index to a named block.">
  <figcaption><strong>Figure 9.1</strong> Read eligibility for frame-local outputs. Plan validation checks declarations and pass order. Recording checks the actual stores, including after a skipped producer. Each 2D texture has one writer, and each cube face can be written once.</figcaption>
</figure>

For example, the frame plan can declare a valid writer for a depth texture
used by a later pass. If the writer targets an unavailable surface and its
policy permits skipping, the consumer still fails if it requires that
depth. When Metal reuses a texture allocation from an idle slot, allocation
reuse alone does not satisfy the read.

[Frame acceptance tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/FrameGraph.test.cpp) ·
[Recording tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/Depth.test.cpp) ·
[Metal frame depth tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/MetalFrameDepth.test.cpp)

## 9.4 Present a surface

The Metal recorder acquires a drawable when a pass needs it. Later passes
in the same frame can reuse it. Presentation is scheduled for a drawable
whose last successful surface pass stores color. The direct forward path
can skip an unavailable surface. The HDR path checks its required drawable
extent before its graph acquires textures.
[Metal pass recorder](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)

</section>
