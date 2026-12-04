# Renderer TODOs

## Frame-local shadow depth

- [x] **Support graph-local depth IDs for shadow producers and receivers.**
  Carry the ID and its texture description in the prepared frame. Resolve it
  after acquiring a GPU frame slot, then use the same handle for the depth
  attachment, the receiver's sampled dependency, and its shader binding.
  Verify that a busy slot leaves the prepared frame intact and that the
  receiver samples the producer's stored depth.
  [Prepared frame](../src/engine/starlight/renderer/frontend/RenderPath.hh) ·
  [Render graph](../src/engine/starlight/renderer/frontend/RenderGraph.cpp)

- [ ] **Skip shadow work for views with no shadow consumer.** Omit the shadow
  branch when shadows are disabled or the view has no eligible receiver. For
  surface views, check drawable availability before acquiring dependent depth.
  Verify that an unavailable view acquires no shadow texture and that an
  independent drawable view still renders.
  [Forward path](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp) ·
  [Drawable acquisition](../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)

- [ ] **Reclaim idle depth cache entries under texture-table pressure.** Do
  this before expanding to variable multi-output workloads. Reproduce the
  failure by caching one texture in each of two completed slots with a
  two-entry table, then requesting two outputs in the next frame. Verify that
  the frame can reclaim the other slot's idle entry while preserving textures
  acquired by the current recording or held by in-flight slots.
  [Frame slots](../src/engine/starlight/platform/metal/MetalDevice.cpp) ·
  [Texture table](../src/engine/starlight/platform/metal/MetalResourcePool.cpp)

## Forward lighting

- [ ] **Support multiple directional and point lights in the forward path.**
  Accumulate contributions from bounded lists of both light types and reject
  requests above the supported limits. Start with one selected shadow caster
  per light type. Define how casters are selected and apply each shadow only to
  its caster's contribution. Verify the existing single-light cases and show
  in the sandbox that fill lights still illuminate shadowed surfaces.
  [Light packing](../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp) ·
  [Forward path](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)

## HDR lighting and tone mapping

- [ ] **Tone-map an HDR forward view to the existing SDR surface.**
  Limit the first milestone to one view, manual exposure, and one tone curve.
  [Current renderer boundaries](renderer-design.md#current-boundaries)

  1. [ ] **Renderable HDR texture.** Add a sampled `RGBA16F` color attachment
     on Metal. Verify that writing and sampling a value above `1.0` preserves
     it.
  2. [ ] **Frame-local color output.** Let one pass produce a texture that a
     later pass samples. Reuse frame-slot lifetimes and validate that the
     producer stores the output before the consumer reads it.
  3. [ ] **Tone-mapping pass.** Draw a fullscreen pass with manual exposure
     and one tone curve. Output linear SDR values to the sRGB surface so it
     encodes them once.
  4. [ ] **Forward-path integration.** Route one view through HDR when enabled.
     Verify depth, shadows, resize, and the direct SDR path.
  5. [ ] **Sandbox comparison.** Add an HDR toggle and exposure controls to
     the material demo. Show details in bright highlights that clip in the
     direct SDR path.

## Emissive materials and bloom

- [ ] **Add emissive materials and bloom after HDR tone mapping is in place.**
  Give the lantern a warm emissive surface and keep its point light for
  lighting nearby geometry. Extract bright pixels from the HDR scene color,
  blur them at reduced resolution, and add the result back before tone
  mapping. Verify in the sandbox that toggling bloom adds a soft halo and
  preserves illumination from the point light.
  [HDR milestone](#hdr-lighting-and-tone-mapping) ·
  [Lantern demo](../src/sandbox/demo/ModelImportDemo.cpp)

## Renderer refactoring

- [ ] **Give each graph attachment slot one source.** Put concrete and
  frame-local outputs in the same slot using a variant. Keep an ordered color
  attachment list and one optional depth attachment. Keep sampled reads
  explicit and typed by color or depth. Resolve graph attachments into the
  existing concrete RHI pass description during recording. Preserve pass
  ordering, store-before-read checks, feedback checks, and frame-slot
  ownership. Verify direct-to-surface passes, flat and cube depth, and a
  post-process pass that reads one frame-local color and writes another.
  [Graph pass description](../src/engine/starlight/renderer/frontend/RenderGraph.hh) ·
  [RHI pass description](../src/engine/starlight/renderer/rhi/RenderPass.hh)

- [ ] **Extract prepared-frame validation from `Renderer.cpp`.** Give the
  frontend validator one entry point for checking attachment declarations,
  draw ranges, live resource dependencies, reflected shader parameters, and
  primitive compatibility before queueing. Pass in the device and resource
  lookups it needs. Share shader-block selection with the draw encoder.
  Keep preparation, queueing, retry, and error reporting in `Renderer`.
  Preserve recording-time checks for skipped producers and resolved native
  attachments. Use the existing rejection tests to verify that invalid
  frames fail before queueing with the same errors.
  [Prepared-frame validation](../src/engine/starlight/renderer/frontend/Renderer.cpp) ·
  [Draw encoding](../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp) ·
  [Acceptance tests](../src/engine/tests/renderer/Textures.test.cpp)

## Multiple render targets

- [ ] **Support multiple color attachments in one render pass.**
  Build on the unified graph attachment list. Carry ordered slots and formats
  through the render graph, pipeline cache, and Metal pipeline. Validate
  matching extents, compatible shader outputs, and independent store and
  sampling rules for each target.
  Verify that one draw writes distinct values to two targets and a later
  pass can sample both.
  [Render graph](../src/engine/starlight/renderer/frontend/RenderGraph.hh) ·
  [Metal pipeline](../src/engine/starlight/platform/metal/MetalGraphicsPipeline.cpp)
