# Render graph

## Pass order

The render path produces an ordered frame plan. Each pass describes its
attachments and names the pass-level shader inputs. Its batches select item
ranges and depth state. Batches in one pass share attachments. The encoder
uses the resolved attachment formats when selecting a graphics pipeline.
[Frame plan](../../../src/engine/starlight/renderer/frontend/RenderPath.hh) ·
[Draw encoder](../../../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp)

## Frame-local attachments

`FrameColorId` and `FrameDepthId` index descriptions in the plan. During
recording, the graph acquires a texture at its writer and resolves later
reads to the texture's table index. A frame-local color output has one writer
and can have multiple named readers. Color validation checks that declarations
have an earlier storing writer. Recording checks that the writer actually ran
and stored an output. A skipped producer leaves the required read unavailable.
[Render graph](../../../src/engine/starlight/renderer/frontend/RenderGraph.cpp) ·
[Frame color tests](../../../src/engine/tests/renderer/Textures.test.cpp)

Depth reads check that a producer stored the texture. Sampling a cube requires
six distinct stored faces in the same recording. A rewrite invalidates an
earlier 2D store, and the graph rejects reading the active depth attachment.
Metal allocates or reuses these textures from the current frame slot. A reused
handle still needs a successful store in this recording.
[Depth validation tests](../../../src/engine/tests/renderer/Depth.test.cpp) ·
[Metal frame textures](../../../src/engine/starlight/platform/metal/MetalFrameTextures.cpp)
