# Renderer TODOs

## Frame-local shadow depth

- [ ] **Skip shadow recording for unavailable direct-to-surface views.**
  The forward path already omits depth passes without an eligible consumer or
  contributing caster, and HDR preflights its required drawable. For the direct
  path, verify that an unavailable view acquires no dependent shadow texture and
  that an independent drawable view still renders.
  [Forward path](../../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp) ·
  [Forward path tests](../../src/engine/tests/renderer/Textures.test.cpp) ·
  [Drawable acquisition](../../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)

- [ ] **Reclaim idle depth cache entries under texture-table pressure.** Do
  this before expanding to variable multi-output workloads. Reproduce the
  failure by caching one texture in each of two completed slots with a
  two-entry table, then requesting two outputs in the next frame. Verify that
  the frame can reclaim the other slot's idle entry while preserving textures
  acquired by the current recording or held by in-flight slots.
  [Frame slots](../../src/engine/starlight/platform/metal/MetalDevice.cpp) ·
  [Texture table](../../src/engine/starlight/platform/metal/MetalResourcePool.cpp)

## Forward lighting

- [ ] **Support multiple directional and point lights in the forward path.**
  Accumulate contributions from bounded lists of both light types and reject
  requests above the supported limits. Start with one selected shadow caster
  per light type. Define how casters are selected and apply each shadow only to
  its caster's contribution. Verify the existing single-light cases and show
  in the sandbox that fill lights still illuminate shadowed surfaces.
  [Light packing](../../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp) ·
  [Forward path](../../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)

## Emissive materials and bloom

- [ ] **Verify the halo in the sandbox.** Press **B** at the same camera pose
  to compare the halo and check that the point light still illuminates
  nearby geometry.
  [Lantern demo](../../src/sandbox/demo/ModelImportDemo.cpp)

## Renderer refactoring

- [ ] **Give each graph attachment slot one source.** Put concrete and
  frame-local outputs in the same slot using a variant. Keep an ordered color
  attachment list and one optional depth attachment. Keep sampled reads
  explicit and typed by color or depth. Resolve graph attachments into the
  existing concrete RHI pass description during recording. Preserve pass
  ordering, store-before-read checks, feedback checks, and frame-slot
  ownership. Verify direct-to-surface passes, flat and cube depth, and a
  post-process pass that reads one frame-local color and writes another.
  [Graph pass description](../../src/engine/starlight/renderer/frontend/graph/FramePass.hh) ·
  [RHI pass description](../../src/engine/starlight/renderer/rhi/RenderPass.hh)

- [ ] **Extract frame plan validation from `Renderer.cpp`.** Give the
  frontend validator one entry point for checking attachment declarations,
  draw ranges, live resource dependencies, reflected shader parameters, and
  primitive compatibility before queueing. Pass in the device and resource
  lookups it needs. Share shader-block selection with the draw encoder.
  Keep preparation, queueing, retry, and error reporting in `Renderer`.
  Preserve recording-time checks for skipped producers and resolved native
  attachments. Use the existing rejection tests to verify that invalid
  frames fail before queueing with the same errors.
  [Frame plan validation](../../src/engine/starlight/renderer/frontend/Renderer.cpp) ·
  [Draw encoding](../../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp) ·
  [Acceptance tests](../../src/engine/tests/renderer/Textures.test.cpp)

## Multiple render targets

- [ ] **Support multiple color attachments in one render pass.**
  Build on the unified graph attachment list. Carry ordered slots and formats
  through the render graph, pipeline cache, and Metal pipeline. Validate
  matching extents, compatible shader outputs, and independent store and
  sampling rules for each target.
  Verify that one draw writes distinct values to two targets and a later
  pass can sample both.
  [Graph pass description](../../src/engine/starlight/renderer/frontend/graph/FramePass.hh) ·
  [Metal pipeline](../../src/engine/starlight/platform/metal/MetalGraphicsPipeline.cpp)
