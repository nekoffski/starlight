# Renderer TODOs

## Frame-local shadow depth

- [ ] **Skip shadow recording for unavailable direct-to-surface views.**
  The forward path already omits depth passes without an eligible consumer or
  contributing caster, and HDR preflights its required drawable. For the direct
  path, verify that an unavailable view acquires no dependent shadow texture and
  that an independent drawable view still renders.
  [Forward path](../../src/engine/starlight/renderer/frame/ForwardRenderPath.cpp) ·
  [Forward path tests](../../src/engine/tests/renderer/ForwardRenderPath.test.cpp) ·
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

- [ ] **Resolve shadow registrations used by the current scene.**
  Once shadows are needed, `resolveShadowReceivers()` validates every entry in
  the path's registration map. An unused registration whose shader was retired
  can therefore reject an otherwise valid scene. Resolve roles for shaders
  present in the scene, and verify that unused stale registrations allow the
  frame while invalid registrations selected by its draws still fail.
  [Receiver resolution](../../src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
  [Forward path tests](../../src/engine/tests/renderer/ForwardRenderPath.test.cpp)

- [ ] **Support multiple directional and point lights in the forward path.**
  Accumulate contributions from bounded lists of both light types and reject
  requests above the supported limits. Start with one selected shadow caster
  per light type. Define how casters are selected and apply each shadow only to
  its caster's contribution. Verify the existing single-light cases and show
  in the sandbox that fill lights still illuminate shadowed surfaces.
  [Light packing](../../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp) ·
  [Forward path](../../src/engine/starlight/renderer/frame/ForwardRenderPath.cpp)

## Emissive materials and bloom

- [ ] **Verify the halo in the sandbox.** Press **B** at the same camera pose
  to compare the halo and check that the point light still illuminates
  nearby geometry.
  [Lantern demo](../../src/sandbox/demo/ModelImportDemo.cpp)

## Multiple render targets

- [ ] **Support multiple color attachments in one render pass.**
  Build on the unified graph attachment list. Carry ordered slots and formats
  through the render graph, pipeline cache, and Metal pipeline. Validate
  matching extents, compatible shader outputs, and independent store and
  sampling rules for each target.
  Verify that one draw writes distinct values to two targets and a later
  pass can sample both.
  [Graph pass description](../../src/engine/starlight/renderer/frame/graph/FramePass.hh) ·
  [Metal pipeline](../../src/engine/starlight/platform/metal/MetalGraphicsPipeline.cpp)
