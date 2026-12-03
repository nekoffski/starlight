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
