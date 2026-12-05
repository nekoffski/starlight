# Renderer design

This document describes the renderer as it is implemented now. The
[sandbox runner](../src/sandbox/DemoRunner.hh) opens the window and drives
the loop. The [shadow demo](../src/sandbox/demo/ShadowDemo.cpp) builds the
scene and submits its frames.

Follow the [knowledge maintenance policy](README.md#maintaining-knowledge-nodes):
no ADRs; update this node from code during development, without speculative
features or interfaces.

## How a frame moves through the system

```mermaid
flowchart LR
    App[Application and assets] --> Proxy[RendererProxy]
    Proxy --> Queue[RenderExecutor command queue]
    Queue --> Renderer[Renderer on render thread]
    Renderer --> Graph[RenderGraph]
    Graph --> RHI[RenderDevice and RenderPassRecorder]
    RHI --> Metal[Metal device, encoders, and surfaces]
```

`RenderingSystem` creates the `RenderDevice`, `Renderer`, and `RenderExecutor`
on its constructing thread, then starts the executor.
The proxy puts commands on the executor's thread-safe queue. The executor
dispatches commands and calls `Renderer::tick()` on its own thread. This keeps
resource operations requested through the proxy and frame recording on the
render thread. See [Renderer messaging](renderer-messaging.md) for the exact
ownership and completion boundaries.

The application submits a `RenderRequest` containing a `RenderScene`, one or
more `RenderView`s, and a clear color. Each scene item has a shader handle, uploaded primitive handles, and named
parameter blocks, including the sandbox's model-to-world transform matrix.
The request also declares the textures and samplers that its
shaders may access, including indirect accesses. Each view names an attached
surface through a `SurfaceHandle` and owns its own shader parameter blocks.
The sandbox supplies each view's camera matrices as a typed snapshot. The
render scene retains references to the directional lights supplied by its CPU
scenes and owns point-light values copied when those scenes are collected.
See [Cameras](camera.md) and [Scene](../src/engine/starlight/scene/Scene.hh).
The renderer queues an owned frame plan after preparation and validation.
`RendererProxy::submit()` waits for acceptance.

For one view, [`Application::draw()`](../src/engine/starlight/app/Application.cpp)
builds a request from the scene, camera, and supplied window and target.
It submits through the same proxy with the caller's render path or the ordinary
forward path. A zero drawable size skips request assembly. A full pending frame
queue returns a draw outcome that the host can use to pace the loop.

The optional CPU
[`RenderRequestBuilder`](../src/engine/starlight/scene/RenderRequestBuilder.hh)
lives in the CPU scene module and builds those same requests before queueing.
Material values and their builder live in the asset module; renderer production
code does not depend on either module. This separation changes no handle or
submission lifetime rules.
[`Materials`](../src/engine/starlight/asset/Material.hh) hold
asset references, captured resource handles and reusable shader blocks and expose read-only access to
that data; draws supply the remaining blocks. The builder copies draw inputs
when added and retains shared materials until destruction. It rejects stale
material bindings before building. Building combines blocks and
dependencies into an owned request without copying or querying shader layouts.
[Renderer acceptance](../src/engine/starlight/renderer/frontend/Renderer.cpp)
checks each view's surface against the device before queueing. It validates each
item's blocks together with the view blocks named by that item's shader.
It rejects missing, duplicate and wrong-sized inputs, as well as unknown
item blocks. Each view also requires unique block names.
Without views, an item's blocks must be complete on their own. This uses
[`ShaderParameterValidator`](../src/engine/starlight/renderer/core/Shader.cpp)
and does not copy a shader layout; backend-native checks remain in recording.
The sandbox draws a spinning cube and a floor from the same uploaded cube
primitive. The floor scales that primitive into a slab.
See [Shader pipeline](shader-pipeline.md)
for the material contract and its non-owning resource handles.

## Resources used by a scene

- **Shader:** `ShaderLoader` reads compiled shader bytes and adjacent JSON
  metadata with entry point names, stages, vertex inputs, and uniforms. Shader
  assets ask the proxy to create a device shader. The Metal implementation loads
  the bytes as a Metal library and looks up those entry points.
- **Primitive:** CPU `GeometryData` from the `geometry/` module contains vertex
  layout, vertex/index bytes, and counts. `GeometryDataBuilder<Vertex3>` copies
  position/normal vectors and texture coordinates with `u32` indices. Upload
  creates a buffer for each byte array and returns a primitive handle; the
  resource pool stores the layout, buffer handles, offsets, and index count. Upload validates byte sizes and triangle
  indices before allocating buffers. The sandbox retains a
  [geometry asset](geometry.md); direct proxy management also remains available.
- **Target:** The application creates a target from a surface provider, such as
  `SDLWindow`. Metal configures its [`CAMetalLayer`](../src/engine/starlight/platform/metal/MetalResourcePool.cpp)
  with `BGRA8Unorm_sRGB` drawables and an sRGB display color space. Clear
  colors and fragment results for SDR presentation use linear RGB. The sRGB
  attachment encodes RGB on write, and alpha stays linear.
- **Pipeline:** The renderer caches a graphics pipeline by shader handle,
  resolved attachment formats, depth state, and primitive vertex layout. The
  [Metal pass encoder](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)
  reports the actual attachment formats, so linear BGRA8 and sRGB BGRA8 use
  separate pipelines. Later draws with the same description reuse the handle.
  Metal requires a vertex shader and a fragment shader for color passes. It
  builds a vertex descriptor using the geometry's explicit attribute locations,
  byte offsets, and stride in reserved buffer slot 30. Frame acceptance rejects
  missing or mistyped shader inputs and permits extra geometry attributes.
  Destroying a shader removes and destroys its
  matching cached pipelines after pending frames and GPU work finish.
  Device creation errors retain their original category and message. If cache
  insertion throws, the renderer destroys the newly created pipeline before
  propagating the exception. Shader retirement collects all matching cache keys
  before destroying any pipeline; a bookkeeping allocation failure leaves the
  shader and cached pipelines alive for retry. The
  [allocation tests](../src/engine/tests/asset/AssetAllocation.test.cpp) exercise
  these failure paths without native GPU allocations.

- **Texture and sampler:** The proxy creates immutable 2D RGBA8 textures and
  linear RGBA16F color cubemaps from owned pixel bytes. Samplers are separate
  reusable nearest/linear, repeat/clamp resources.
  The asset system retains shader/texture/sampler handles behind strong references;
  its engine-thread `update()` publishes replacements and processes cleanup.
  Handles identify stable shader table indices; generations reject stale CPU
  references after release and reuse. Each table has at most 64 entries; texture
  allocation also respects `Config::Renderer::maxTextures`.
- **Shader parameters:** Scene items carry named byte blocks. Metal binds them
  by reflected location and size. It builds a separate immutable argument-table
  snapshot for each draw item from its sampled resources and marks those textures
  resident for vertex and fragment access. An empty list supplies zero texture
  or sampler handles. This path requires Metal 3. See
  [item recording](../src/engine/starlight/renderer/frontend/Renderer.cpp).

Metal color attachments target surfaces or sampled `RGBA16Float` textures
acquired during recording. The RHI also supports sampled depth attachments.
[Attachment recording](#depth-attachments-and-draw-state)

See [Shader pipeline](shader-pipeline.md) for the table layout, reflection
limits, and the sandbox's vertex texture coordinates.

## Recording a request

Each submission supplies a [`RenderPath`](../src/engine/starlight/renderer/frontend/RenderPath.hh).
The one-argument submission uses an ordinary `ForwardRenderPath`.
During acceptance, the path prepares a `FramePlan` with owned attachments,
pass parameters, draw items and sampled dependencies. Each draw batch selects a
range from the frame's draw items. The renderer validates and queues this plan. The
graph resolves frame-local color and depth dependencies and records the
passes in the plan.

[`ForwardRenderPath`](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)
packs finite typed camera matrices into each view's `view` block and orders the
passes. [Forward lighting](../src/engine/starlight/renderer/lighting/ForwardLighting.cpp)
plans shadow passes, draw ranges, and receiver bindings. The scene and the
render request share immutable
[`DirectionalLight`](../src/engine/starlight/renderer/lighting/DirectionalLight.hh)
values. The lighting module prepares
[`ForwardLightingParameters`](../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp)
from those values. It uses the normalized direction for shadow projection and
supplies the direction and intensity in the `forwardLighting` block for each
opaque pass. Zero lights supply zero direct illumination. Preparation rejects
multiple light references, missing references, nonfinite inputs, zero
directions, and negative intensities before queueing.

The forward path also accepts up to one [`PointLight`](../src/engine/starlight/renderer/lighting/PointLight.hh)
by value in `RenderScene::pointLights`. The lighting module validates the
descriptor and packs the world position, range, color, and intensity into
`forwardPointLight` for opaque draws. An empty list supplies zero point-light
intensity. See the [shader pipeline](shader-pipeline.md#point-light) for
attenuation and binding.

For each view, the path adds one opaque pass and supplies its depth-test and
write policy. Its attachment uses the request's clear color, `LoadOp::clear`,
and `StoreOp::store`. The path schedules shared point-shadow passes first and
each directional-shadow pass before the opaque pass that samples it.

When the scene supplies a skybox, the request carries a `SkyboxBackground`
with the resolved resource handles. `SkyboxDrawFactory::forView()` combines
that background with camera matrices and shader metadata to produce a
`RenderItem`. The forward path schedules it as a fullscreen batch after
opaque geometry in the same pass.
The sky batch tests equal to the cleared depth of 1 and leaves depth unchanged.
It declares the color cube and sampler as draw and frame dependencies. In HDR
the sky writes linear radiance into the scene color attachment before bloom
and tone mapping. Views without camera matrices use their clear background.
[Forward path](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp) ·
[Renderer background](../src/engine/starlight/renderer/sky/Background.hh) ·
[Skybox draw factory](../src/engine/starlight/renderer/sky/SkyboxDrawFactory.cpp)

The default path draws opaque items to the surface with surface depth.
`ForwardRenderPathBuilder` selects surface output or tone mapping and configures
shadows and bloom independently. `build()` copies the settings into a path
that callers can supply through `DrawOptions.path`. Setter order is independent
of pass order. The builder checks exposure, bloom strength, and bloom's
requirement for tone mapping. Frame preparation and submission check the
view and live resources.
[Forward path and builder](../src/engine/starlight/renderer/frontend/ForwardRenderPath.hh)

HDR requires one view with a valid pixel extent, captured by
`Application::draw()` with the camera matrices. The opaque pass stores
linear color in an RGBA16Float target and discards its matching D32 attachment
after depth testing. Shadow maps keep their stored depth. The frontend passes
the stored color ID and view surface to the tone-mapping helper, which builds
the final fullscreen pass. The caller retains the shader and triangle through
acceptance. [Forward path](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp) ·
[Application draw](../src/engine/starlight/app/Application.cpp) ·
[Tone-mapping shader contract](shader-pipeline.md#tone-mapping)

`enableBloom()` adds three half-resolution filter passes between opaque HDR
and tone mapping. The final pass uses the same shader in either configuration.
`disableBloom()` removes the filter passes and binds the scene texture to both
color inputs at zero bloom strength. When enabled, the caller supplies the
two filter shaders and retains them through acceptance.
[Bloom shader contract](shader-pipeline.md#bloom-filters)

The sandbox creates its own `ForwardRenderPath` after its shader assets are
published and supplies it through
[`RendererProxy::submit()`](../src/engine/starlight/renderer/RendererProxy.cpp).
It selects shadowed lighting by constructing the path with
[`ForwardShadowSettings`](../src/engine/starlight/renderer/lighting/ForwardLighting.hh).
Default construction selects unshadowed lighting.
Settings provide a shared rigid depth shader and registrations keyed by ordinary
color shader handle. Each registration can enable rigid casting, supply a
receiver variant, or do both. When preparing a shadowed frame, the lighting
module uses live shader reflection to validate these registrations and the
depth and receiver binding contracts. Optional point shadow settings supply
the cube resolution, near plane, world-space receiver bias, and a nearest,
clamp-to-edge sampler.
The caller retains the shader and sampler assets used by the path.

A view with typed camera matrices gets a shadow pass when a directional light
contributes and the scene has both a registered receiver and an opted-in caster
using a shader registered for rigid depth. Caster draws use the original primitive
selections and the item-local `transform` block. The path reuses the caster draw
range across views. Each consuming view fits its own projection and declares a
separate stored-depth output and read. A contributing point light with
`castsShadows` enabled uses the same caster range when point settings and
a point-capable receiver are present. The path records six faces into one
frame-local depth cube and shares its read across views.

The shadowed opaque passes use one shared color range with registered
receivers for the active shadow modes. Views that use neither mode draw
the ordinary color range. A receiver can be selected in a view where one of
its reflected shadow maps is unavailable. Receiver shaders check map
availability before sampling. A camera-less view can consume the point map
and still supplies any required camera block through its explicit parameters.
The directional writer and receiver share the `shadowView` matrix. Each receiver
gets the `shadowDepth` or `pointShadowDepth` table index from the graph. These
names are reserved for path-supplied blocks in shadowed passes. The point shadow
sampler is a dependency of the frame and of the draws that can sample it.
[Forward preparation](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)

For each item, recording selects view blocks the same way as acceptance.
The first primitive's pipeline is bound before the item supplies its shader
parameters and resource tables. The item's remaining primitives reuse those
bindings across pipelines for the same shader. Each draw binds vertex/index
buffers and calls `drawIndexed()` with the selected range.
Selections without a range draw the whole primitive. Acceptance validates range
bounds and complete triangle alignment. Metal draws triangles with 32-bit
indices and converts first-index offsets to bytes inside the backend.

[`DrawListEncoder`](../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp)
turns the pass plans into a graph and records each pass's draw batches
in order. A batch selects a range of items and a depth state. Batches share
the pass's attachments, view parameters, and resolved frame texture reads.
It owns the pipeline cache, selects pipelines, binds parameters and buffers,
and issues draws. A failed binding or draw stops recording the pass.
The [Metal encoder](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)
gets the binding layout from the active pipeline's shader record. Switching
shaders or failing a parameter bind requires a successful bind before drawing.
Graph callbacks borrow the draw list encoder, batches, parameters, and scene items
for synchronous recording.
[Renderer tests](../src/engine/tests/renderer/Textures.test.cpp)
cover view snapshots, unavailable surfaces, and failed-frame recovery.

```mermaid
flowchart TD
    Request[Owned request snapshot] --> Views[Forward path visits each view]
    Views --> Shadow[Prepare depth for consuming views]
    Shadow --> Pass[Add opaque pass with depth read]
    Views --> Pass
    Pass --> Items[For each scene item]
    Items --> Primitives[For each primitive]
    Primitives --> Pipeline[Find or create pipeline for shader, formats, layout and depth state]
    Pipeline --> Draw[Bind pipeline and buffers; draw indexed]
```

[`RenderGraph`](../src/engine/starlight/renderer/frontend/RenderGraph.cpp) owns
the pass descriptions and records them in insertion order. A pass can declare
`sampledDepthOutputs` to require stored 2D depth produced earlier in that graph.
The latest pass targeting each 2D depth texture must record successfully
with `StoreOp::store`. A skipped or discarded rewrite invalidates an older
write. The graph rejects a read from the active depth attachment or a read
without an available producer. These declarations cover ordering. Draws still
declare sampled texture handles in their shader resource dependencies for
binding and residency.

The frame plan owns an ordered list of frame-local depth texture
descriptions. A `FrameDepthId` is an index into that list. A writing pass
supplies the ID, a whole 2D or named cube-face target, and a clear value.
The graph acquires one texture at the first writer. A description with no
writer uses no GPU texture slot. Later passes refer to the ID, the expected
texture shape, and a reflected parameter block. A cube read requires six
distinct face stores in the current recording. A skipped face remains
unavailable even if the GPU frame slot reused the same handle. Every face
write to a frame-local cube uses that cube's ID. The graph resolves the read
to a 16-byte block containing the texture table index, an availability word
set to one, and two zero words. A zeroed block describes an unavailable
shadow map. Texture index zero remains usable with availability set.
The draw encoder adds the resolved texture to the sampled dependencies of
draws whose shader declares that block.

A pass plan can declare one frame-local color output or target a surface.
A `FrameColorId` indexes the frame's owned color texture descriptions. Each ID
has one writer, which clears the output and identifies it by ID. A frame-local
color output uses explicit depth when needed, with equal extents for declared
color and depth textures. A pass can declare multiple named reads of earlier
stored outputs. The recorder allocates at each writer and publishes its handle
only after a successful store. A skipped writer leaves its read unavailable.
The draw encoder supplies each named block as four 32-bit words with the
texture table index in the first word. Distinct names can refer to the same
output. The encoder adds that texture once to the draw's sampled dependencies.
Acceptance checks that each draw's shader declares every color-read block,
uniqueness across view and frame texture bindings, and color-texture array
coverage for the configured table capacity. [Render graph](../src/engine/starlight/renderer/frontend/RenderGraph.cpp) ·
[Acceptance](../src/engine/starlight/renderer/frontend/Renderer.cpp)
[Graph declarations](../src/engine/starlight/renderer/frontend/RenderGraph.hh) ·
[Draw bindings](../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp)

The RHI boundary uses handles and small descriptions rather than exposing
Metal objects to `Renderer`. `RenderDevice` owns resource creation, frame
submission, and GPU idle waiting. `RenderPassRecorder` opens a pass, runs its
callback with a `RenderPassEncoder`, and closes the pass. The encoder binds
pipelines and buffers and records draws. Only graphics render passes are
implemented.

## Submitting and presenting

`Renderer::submit()` queues at most `maxFramesInFlight` frame plans
(default: 3). `tick()` tries the oldest. The Metal device has the same
number of frame slots, each guarded by a latch released when its command buffer
completes. If the next slot is busy, the device returns
`tooManyFramesInFlight` before recording. The renderer keeps the queued work
and retries it on a later tick. On successful submission the renderer removes
the recording and Metal advances its frame slot. Other recording or submission
errors are logged and the queued work is dropped.

For a surface pass, the Metal recorder gets a drawable from the surface layer
when it needs the attachment. It reuses that drawable if another pass in the
same frame uses the same surface. It creates a Metal render encoder, translates
the pass's load and store operations, records the callback, and ends the
encoder. It schedules presentation when a drawable's last successful surface
pass stores color, then commits the command buffer. Submission returns after
commit. GPU completion happens later.

HDR recording reserves the drawable before graph execution and compares its
actual size with the queued view. A missing or differently sized drawable
consumes the queued frame without allocating HDR or shadow textures or
presenting. A later frame uses its own view snapshot.
[Drawable check](../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp) ·
[Presentation](../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)

If a direct surface has no drawable, the recorder returns
`renderSurfaceNotDrawable`. The forward path marks its direct opaque passes
to skip on this error. Required
passes propagate the error, and other recording failures stop the frame.
Metal commits the command buffer only after successful recording. On shutdown,
`RenderingSystem` stops the executor and waits for the device's frame slots to
finish.

## Depth attachments and draw state

The [forward path's opaque pass configuration](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)
selects a depth attachment, `less` comparison and depth writes. Requests contain
scene/view data and no depth switch. The default renderer records one opaque
pass per view; every view starts with a cleared attachment. Projection remains
right-handed with 0..1 depth.

[`RenderPassDescription::depthAttachment`](../src/engine/starlight/renderer/rhi/RenderPass.hh)
specifies a depth format, clear value (0..1), store operation and a typed
target. The default `SurfaceDepth` uses the depth buffer for the pass's single
color surface. The opaque pass clears and discards that depth each time.
`DepthTexture2D` attaches the whole 2D texture. `DepthCubeFace` attaches one
named face of a cube. These two targets allow depth-only passes. Each depth
pass begins with a clear. `StoreOp::store` preserves the written depth.
[Metal attachment binding](../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)

[`RenderDevice::createDepthTexture`](../src/engine/starlight/renderer/rhi/RenderDevice.hh)
allocates a private, tracked, single-mip D32 texture at the requested size.
It accepts a 2D texture or a square cube through the shared
[`TextureShape`](../src/engine/starlight/renderer/core/Texture.hh) enum.
The render-thread caller owns its `TextureHandle` and releases it through
`destroyTexture` after use. RHI passes can write individual cube faces.
Metal binds 2D and cube depth textures through separate indexed arrays.
A sampling pass declares the handle in its texture dependencies. Color and
depth arrays can share one parameter block. The encoder rejects a draw that
declares its active depth target as a sampling dependency.
[Metal allocation](../src/engine/starlight/platform/metal/MetalResourcePool.cpp) ·
[Metal shader bindings](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)

[PointShadowProjection](../src/engine/starlight/renderer/lighting/PointShadowProjection.cpp)
builds six right-handed 90-degree projections from a point light's position
and range. The point-shadow readback test records those faces using the
rigid caster and compares receiver depth with the selected face's stored depth.
The receiver uses the dominant component of the light-to-receiver vector for
projection depth. Range and receiver bias use world-space distance.
[Point shadow sampling](../assets/shaders/lighting/point_shadow_sampling.slangh) ·
[GPU readback](../src/engine/tests/renderer/MetalStoredDepth.test.cpp)

During frame recording, the caller can use
[`RenderPassRecorder::acquireSampledDepthTexture()`](../src/engine/starlight/renderer/rhi/RenderPassRecorder.hh)
for a sampled depth target owned by the GPU frame slot. Each acquisition in
that frame returns a distinct handle. After GPU completion, Metal can reuse
an allocation from the same slot if its format, dimensions, and shape match.
[Metal frame texture allocations](../src/engine/starlight/platform/metal/MetalFrameTextures.cpp)

The Metal pass recorder also acquires sampled `RGBA16Float` color attachments
from the active frame slot. A color attachment can target the acquired texture
handle. Metal checks its format, shape, and render-target usage before opening
the pass. The texture holds linear values above `1.0`. Store the pass output to
sample it through the indexed texture table in a later pass of that recording.
The encoder rejects a dependency that samples its active color attachment.
[Recorder API](../src/engine/starlight/renderer/rhi/RenderPassRecorder.hh) ·
[Metal recording](../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)

Cached color and depth allocations share the indexed table with caller-owned
textures. A resized allocation can replace an unused entry from the completed
slot. Successful recording retains the allocations used by the frame and
reclaims the rest. Failed recording releases that slot's cached allocations
and permits a new attempt. Device destruction waits for all slots before
releasing their caches.
[Metal device submission](../src/engine/starlight/platform/metal/MetalDevice.cpp)

[`DepthState`](../src/engine/starlight/renderer/core/Depth.hh) describes comparison
and writes. The frontend chooses that policy per batch. Acceptance checks
it against the pass's declared depth attachment.
`always` with writes disabled
produces no depth rejection or updates, even when a compatible attachment is
present. Read-only testing uses a comparison such as `less` with writes disabled.
A pipeline's attachment format must match the active pass, including when testing
is disabled. Testing or writing without a declared attachment is rejected.
The [pipeline description](../src/engine/starlight/renderer/rhi/GraphicsPipeline.hh)
uses `AttachmentFormats` for the expected color and depth formats. Cache equality
includes both formats and the depth state. For each draw, the frontend gets the
resolved formats from `RenderPassEncoder::attachmentFormats()` before looking up
or creating a pipeline. Attachment handles, dimensions, and clear/load/store
settings belong to the pass. [Draw recording](../src/engine/starlight/renderer/frontend/Renderer.cpp)

The [Metal recorder](../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)
validates the depth texture handle and requires matching dimensions when a pass also attaches color.
The [resource pool](../src/engine/starlight/platform/metal/MetalResourcePool.cpp)
caches one private, tracked `Depth32Float` texture per surface and replaces it on
resize. Tracked hazards handle reuse on the device's command queue. Retaining
command buffers keep replaced attachments alive through GPU execution. These
attachments are not sampled texture assets or shader-table entries.

[Metal pipelines](../src/engine/starlight/platform/metal/MetalGraphicsPipeline.cpp)
validate depth state at creation. A pipeline with only a depth format uses the
vertex stage. The [pass encoder](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)
reads the actual formats from the resolved Metal attachment textures and checks
both for equality before binding a pipeline. The recorder accepts clear-only
passes with multiple color attachments. Pipeline draws support a single color
attachment at slot zero.

[`Depth.test.cpp`](../src/engine/tests/renderer/Depth.test.cpp) checks compatibility,
invalid state, cache identity, and graph depth dependencies. Native readback tests in
[`MetalDepth.test.cpp`](../src/engine/tests/renderer/MetalDepth.test.cpp) check
near/far drawing in both orders, read-only testing, disabled testing with/without
an attachment, resize/reuse and attachment replacement while commands retain it.
[`MetalStoredDepth.test.cpp`](../src/engine/tests/renderer/MetalStoredDepth.test.cpp)
samples stored depth in a later graph pass. It verifies both a clear-only
producer and a producer that draws a triangle.

The renderer's `lighting/` directory contains
[`DirectionalShadowProjection::fit`](../src/engine/starlight/renderer/lighting/DirectionalShadowProjection.hh).
It computes a world-to-shadow clip matrix from a camera and a direction toward
the light without using the frame graph or device. It fits the camera's
finite 0..1 frustum in light space after capping
its depth along view -Z at the shadow distance. A separate caster reach
extends the light's near plane in world units, allowing off-camera geometry
toward the light to cast onto visible receivers. The CPU tests cover coverage
limits, independent camera transforms, and nearly vertical lights.
[Projection tests](../src/engine/tests/renderer/DirectionalShadowProjection.test.cpp)

## Current boundaries

The implemented backend is Metal. `Platform::createRenderDevice()` selects it
for Metal builds; the Vulkan branch has no device implementation. The render
graph accepts surface targets and frame-local sampled color and depth
attachments. The stock forward path supports direct surface rendering and
HDR output with configurable bloom. The lighting module supports one
world-space directional light and one point light with shadows.
The sandbox's
[material scene](../src/sandbox/MaterialScene.cpp) uses one shared sphere
upload for three surfaces and casts hard shadows through the forward path.
`MaterialScene` owns the scene, draw options, and shader references for the
shadow path. It retains a nearest, clamp-to-edge sampler when point shadows are
enabled. [MaterialDemo](../src/sandbox/demo/MaterialDemo.cpp) and
[PointLightDemo](../src/sandbox/demo/PointLightDemo.cpp) each own their camera
and forward the scene and options to `Application::draw()`. `MaterialDemo`
uses the same scene and shadow settings for both outputs. Its unlit comparison
ramp produces linear values up to four, and the demo retains its tone-mapping
shader and fullscreen triangle. `PointLightDemo` enables point shadows and
updates the scene-owned light's position each frame.

The default sandbox demo builds two HDR paths at the same exposure and switches
between them with **B**. It retains the fullscreen triangle and post-process
shaders. The lantern uses a metallic–roughness material with warm emissive
radiance, and the point light illuminates nearby geometry independently.
[Model import demo](../src/sandbox/demo/ModelImportDemo.cpp)

Materials are CPU parameter values. The stock
[metallic–roughness shader](../assets/shaders/metallic_roughness.slang)
evaluates opaque surfaces with the same directional-light block as the
legacy lit shader. Materials select a shader and supply its reflected
parameters through the existing draw preparation path. The metallic–roughness
surface block carries constant emissive radiance. Both the ordinary shader and
the registered shadow receiver add emission after lighting. This affects the
surface color, while scene lights illuminate nearby geometry.
[Material parameters](shader-pipeline.md#cpu-materials-and-draw-preparation)
Uploaded color textures have one mip level and take pixel bytes at creation.
Metal samples linear and sRGB RGBA8 2D uploads and linear RGBA16F cube uploads.
See [shader texture sampling](shader-pipeline.md#mixed-resource-binding) for
format selection.
The current `Vertex3` contains position/normal `float3` fields and `float2`
texture coordinates. Vertex input reflection, geometry uploads, and Metal vertex
fetching support `float32` vectors of two, three, or four elements. Attributes
use one stream with explicit stride, locations, and byte offsets; padding is
supported. Layouts permit up to 16 attributes at locations 0..15, stride up to
2048 bytes, and four-byte-aligned stride/offsets.

Shader/texture/sampler/primitive destruction drains pending frame requests and waits for
GPU idle before reclaiming resources or slots. This is deliberately blocking;
there is no deferred GPU retirement queue. Direct device-buffer destruction is
immediate. See [Renderer messaging](renderer-messaging.md).

## Source references

- [ShaderLoader](../src/engine/starlight/asset/loaders/ShaderLoader.cpp) and
  [Vertex3](../src/engine/starlight/geometry/Vertex.hh)
- [CPU geometry data](../src/engine/starlight/geometry/GeometryData.hh),
  [typed builder](../src/engine/starlight/geometry/GeometryDataBuilder.hh), and
  [RendererResourcePool](../src/engine/starlight/renderer/frontend/RendererResourcePool.cpp)
- [Renderer](../src/engine/starlight/renderer/frontend/Renderer.cpp) and
  [RenderGraph](../src/engine/starlight/renderer/frontend/RenderGraph.cpp)
- [MetalGraphicsPipeline](../src/engine/starlight/platform/metal/MetalGraphicsPipeline.cpp),
  [MetalDevice](../src/engine/starlight/platform/metal/MetalDevice.cpp), and
  [MetalRenderPassRecorder](../src/engine/starlight/platform/metal/MetalRenderPassRecorder.cpp)
