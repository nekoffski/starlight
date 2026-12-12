# Render graph

## Pass order

The render path produces an ordered frame plan. The planning, graph, and draw
recording code lives under `renderer/frame/`. Each pass describes its
attachments and names the pass-level shader inputs. Each pass references its draw lists in execution order and sets a depth
state for each list. Acceptance checks the declarations before queueing.
The draw encoder walks the accepted pass list directly and executes each
pass through the frame pass recorder. All lists in a pass share its resolved attachments.
The encoder uses their formats when selecting a graphics pipeline.
[Frame plan](../../../src/engine/starlight/renderer/frame/RenderPath.hh) ·
[Pass validation](../../../src/engine/starlight/renderer/frame/graph/FramePassValidation.cpp) ·
[Draw encoder](../../../src/engine/starlight/renderer/frame/DrawListEncoder.cpp)

## Frame-local attachments

Each pass has one optional depth attachment. Its target identifies where the
pass writes. `WindowDepth` uses the depth buffer paired with the window color
attachment. `Depth2D` and `CubeFaceDepth` use a frame texture ID. A cube write
also names its face. The graph resolves the target to a backend attachment
during recording. A scene pass can sample several shadow maps while writing
its own depth.
[Pass declaration](../../../src/engine/starlight/renderer/frame/graph/FramePass.hh) ·
[Shadow planning](../../../src/engine/starlight/renderer/lighting/ForwardLighting.cpp)

`FrameColorId` and `FrameDepthId` index descriptions in the plan. During
recording, the graph acquires a texture at its writer and resolves later
reads to a texture handle. Draw parameter binding packs the shader table
index into the named parameter block. A frame-local color output has one writer
and can have multiple named readers. Color validation checks that declarations
have an earlier storing writer. Recording checks that the writer actually ran
and stored an output. A skipped producer leaves the required read unavailable.
[Pass recording](../../../src/engine/starlight/renderer/frame/graph/FramePassRecorder.cpp) ·
[Draw parameter binding](../../../src/engine/starlight/renderer/frame/DrawParameters.cpp) ·
[Frame color tests](../../../src/engine/tests/renderer/FrameGraph.test.cpp)

Each `ColorAttachmentPlan` declares a surface or a frame color ID and its load,
store, and clear policy. Recording resolves it to a backend `ColorAttachment`.
A frame color target must clear on entry and occupy the pass's sole color
slot, as in the HDR scene and bloom passes.
[Color slot declaration](../../../src/engine/starlight/renderer/frame/graph/FramePass.hh) ·
[Bloom filter passes](../../../src/engine/starlight/renderer/postprocess/Bloom.cpp)

Acceptance checks depth reads against earlier declared stores and rejects
duplicate writes and reads of the active depth attachment. The write table
has one entry per 2D texture and one per cube face. Recording uses the same
layout to track actual stores and checks feedback against the resolved
texture handle. A reader needs a successful store of every entry for its
texture. Metal allocates or reuses textures from the current frame slot.
[Declaration checks](../../../src/engine/starlight/renderer/frame/graph/FramePassValidation.cpp) ·
[Texture tracking](../../../src/engine/starlight/renderer/frame/graph/FrameTextures.cpp) ·
[Depth validation tests](../../../src/engine/tests/renderer/Depth.test.cpp) ·
[Metal frame textures](../../../src/engine/starlight/platform/metal/MetalFrameTextures.cpp)
