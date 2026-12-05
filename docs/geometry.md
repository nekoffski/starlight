# Geometry assets

[`AssetSystem::createGeometry()`](../src/engine/starlight/asset/AssetSystem.cpp)
accepts owned CPU [`GeometryData`](../src/engine/starlight/geometry/GeometryData.hh)
and returns a strong
[`GeometryRef`](../src/engine/starlight/asset/Geometry.hh). Creation uses the
existing asynchronous primitive command; the command owns copies of the vertex
and index bytes. `update()` publishes the resulting `PrimitiveHandle`, or exposes
the creation error through the reference. `waitForPending()` provides blocking
startup publication. Geometry assets are immutable after creation.

Copies of a reference retain the same geometry. Independent creation calls make
distinct assets. References expose the shared asset readiness/error/version
interface; they stay on the asset system's engine thread. Retain a reference
through draw preparation and submission, then release it before asset shutdown.
The [sandbox demo](../src/sandbox/demo/ShadowDemo.cpp) uploads one procedural cube
and creates two CPU meshes that share the geometry reference and GPU buffers.
Each mesh uses the full index range and a different checkerboard material. The scene
holds an instance of each single-node model. One spins and the other stays
fixed. Model preparation generates their per-node transform blocks, and the
opaque pass depth-tests both cubes.

## CPU geometry data

[`geometry/GeometryData.hh`](../src/engine/starlight/geometry/GeometryData.hh)
contains the vertex layout, owned vertex/index bytes, and counts. It has no asset
reference or uploaded resource handle. The layout uses the shared value types
in `renderer/core/ShaderDataLayout.hh`; no device or renderer instance is needed
to construct the data.

[`GeometryDataBuilder<T>`](../src/engine/starlight/geometry/GeometryDataBuilder.hh)
is an optional typed producer for procedural geometry. Its `GeometryVertex`
concept requires trivially copyable vertices with `T::layout()` returning
`VertexLayout`. It copies vertex bytes, preserving their explicit stride and
member offsets. [`Vertex3`](../src/engine/starlight/geometry/Vertex.hh) is one
CPU vertex definition; other supported definitions can supply their own layout.
Callers can also populate `GeometryData` directly with bulk bytes and counts.

The same value is accepted by `AssetSystem::createGeometry()` and
[`RendererProxy::createPrimitiveAsync()`](../src/engine/starlight/renderer/RendererProxy.cpp).
The proxy copies it into the owned renderer command. Source data can be modified
or discarded after the call. `GeometryAsset` retains the uploaded handle rather
than keeping a permanent CPU copy; source-data retention belongs to the caller.
Draw selections and GPU-backed primitive handles remain renderer concepts.

## CPU meshes

[`Mesh`](../src/engine/starlight/asset/Mesh.hh) is a shared read-only collection of
`MeshPart` values. Each part retains one `GeometryRef`, an optional index range,
and a `MaterialRef`. Parts can share an upload or use separate uploads; multiple
meshes can share geometry and materials without copying GPU buffers or material
blocks. `MeshRef` shares the CPU mesh itself. Meshes are CPU compositions, not
records in `AssetSystem`.

`Mesh::create()` is the public construction path from parts. It rejects empty
collections, missing materials and unpublished or invalid geometry. It copies/moves
the part descriptions; subsequent edits to the source collection do not change
the mesh. Index bounds remain renderer validation.

[`RenderRequestBuilder::addMesh()`](../src/engine/starlight/scene/RenderRequestBuilder.cpp)
collects a `MeshDraw`: a strong mesh reference plus copied per-draw blocks and
extra dependencies. Build resolves each part into an existing renderer item,
combining its material with those blocks. Reusing one mesh with different blocks
produces independent instances. Mixed `addDraw()` and `addMesh()` calls retain
insertion order. Materials still undergo resource-version validation at build.

The builder retains mesh geometry and materials; keep it or another owner alive
through submission acceptance. Produced requests contain only copied bytes and
non-owning handles. Releasing CPU owners after acceptance uses the existing
renderer retirement guarantee. Meshes contain no instance transform or hierarchy.

## CPU models

[`Model`](../src/engine/starlight/asset/Model.hh) holds a shared read-only array of
`ModelNode` values. Each node has a name, an optional parent index, a finite
`localToParent` matrix, and an optional `MeshRef`. A node without a parent is a
root; one without a mesh is a grouping node. Multiple roots and repeated mesh
references are supported. Names may be empty or repeated; parent links use array
indices. Local matrices are stored directly, with no TRS decomposition or second
cached representation.

`Model::create()` is the public construction path from nodes. It requires a
nonempty array with every parent preceding its children. This ordering rejects
cycles and invalid parent indices and permits iterative transform composition.
It copies/moves the node array; source edits do not change the model. Meshes
retain the geometry and materials. Models are CPU compositions, not records
in `AssetSystem`.

`Model::fromGeometry(geometry, material, name)` creates one root at the
identity transform with a single mesh part covering the whole geometry.
It uses the same validation as `Mesh::create()` and `Model::create()`.
The name is optional.

[`RenderRequestBuilder::addModel()`](../src/engine/starlight/scene/RenderRequestBuilder.cpp)
collects a `ModelDraw` containing a strong `ModelRef`, a copied `modelToWorld`
matrix and extra shader parameters. Build computes each node's world matrix as
`parentToWorld * localToParent`, starting roots with the instance matrix. It
rejects non-finite instance matrices and composition overflow. Mesh-bearing nodes
expand through the existing mesh preparation path in array order; grouping nodes
emit no items. Mixed model, mesh and primitive batch draws retain insertion order.

Each mesh-bearing node uses the stock 128-byte `transform` block containing two
column-major matrices. The second matrix holds the inverse transpose of the
first matrix's linear part. Preparing this block rejects non-affine or singular
world transforms and normal matrices outside the float range.
[Transform layout and packing](../src/engine/starlight/renderer/core/TransformParameters.cpp)

Additional blocks are copied to each node's draws. Supplying another `transform`
block causes renderer acceptance to reject the duplicate. Mesh and primitive
batch draws can supply custom parameter layouts.
Keep a model/builder or other resource owners alive through submission acceptance.
The [sandbox demo](../src/sandbox/demo/ShadowDemo.cpp) creates its cube and floor
with `Model::fromGeometry()` and updates the spinning cube before passing its
scene to `Application::draw()`.

### Loading static models from files

[`AssetSystem::loadModel(path, material)`](../src/engine/starlight/asset/AssetSystem.cpp)
loads glTF 2.0 on the engine thread and returns a `ModelRef` with published
geometry. Paths are absolute or relative to the configured assets directory.
Every primitive uses the supplied ready material, which must support `Vertex3`
on the same renderer.

GLB uses embedded resources. JSON `.gltf` can reference local buffer and image
files relative to the document directory. The document and sidecar reads
share a 64 MiB limit. Sidecar paths are percent-decoded once and checked
lexically for traversal. Schemes, authorities, absolute paths, queries,
fragments, and backslashes are rejected. The last component of each file must
be a regular file. Intermediate directory symlinks follow normal filesystem
resolution, so these checks assume trusted project directories.
[File reader](../src/engine/starlight/asset/loaders/GltfFileReader.cpp)

The loader selects the declared default scene or the only scene in the file.
It preserves local matrices, parent order, and sharing between nodes that
reference the same mesh. Triangle lists use float positions and normals,
optional UV0, and 32-bit upload indices. Missing UVs are zero. Non-indexed lists
receive sequential indices. The loader rejects extensions, animation,
skinning, morphs, and sparse accessors.
It checks file and geometry sizes, instantiated primitive counts, accessor
ranges, and drawable transforms before queueing uploads. If upload or final
material validation fails, the existing asset stores retire the dropped
geometry references on the next update or drain.
[glTF loader](../src/engine/starlight/asset/loaders/GltfLoader.cpp)

The `loadModel(path, metallicRoughnessShader)` overload builds materials from the
selected scene's opaque base-color, metallic, and roughness factors. Pass a
published shader that uses the stock metallic–roughness interface. Primitives
referencing the same source material share a `MaterialRef`. Unassigned parts
share the glTF default material with white base color and metallic and
roughness both set to one. Base-color PNG and JPEG images come from embedded
buffer views or local image sidecars and require UV0. The loader decodes RGBA8
rows in source order and uploads them as sRGB. It checks dimensions and a
128 MiB decoded-image budget before upload. Each referenced image is uploaded
once per import. Factor-only materials sample a shared white texel. Samplers
share by effective settings.
With one mip level, the importer uses the filter within the base level and
defaults unspecified filters to linear. It supports equal min/mag filtering
with matching repeat or clamp-to-edge on both axes.

The loader publishes geometry, textures, and samplers before returning the
model. Imported opaque materials cast shadows when the caller's render path
supports the shader. The shader overload rejects texture maps beyond base
color, vertex colors, nonzero emission, double-sided materials, and non-opaque
alpha modes used by the selected scene. The material overload applies the
supplied material to every part regardless of those authored appearance settings.
[Image decoder](../src/engine/starlight/asset/loaders/ImageLoader.cpp) ·
[Material publication](../src/engine/starlight/asset/AssetSystem.cpp) ·
[Stock material shader](../assets/shaders/metallic_roughness.slang)

The sandbox imports a reference trail marker and shares its meshes with a
lantern model. The lantern copies the node array and adds an emissive lens
under its housing. The housing uses the authored base-color image, and the
two feet share one mesh and a factor-only material under the same transformed
parent. A point light belongs to the lantern entity and follows its transform.
The demo toggles the light in a transaction and handles controls on the
expired entity after deletion.
[Model import demo](../src/sandbox/demo/ModelImportDemo.cpp) ·
[Demo controls](../README.md#sandbox-shaders) ·
[Blender export script](../assets/models/trail_marker/export.py)

## HDR skybox panorama

`AssetSystem::loadTexture(path)` selects a loader from the path extension.
It currently accepts `.hdr` files containing a 2:1, top-to-bottom Radiance
RGBE panorama and queues a linear `rgba16float` cubemap upload with 256-pixel
faces. The loader
accepts flat images and images with channel-RLE scanlines, using `-Y` followed
by `+X`. Ancillary color metadata is left uninterpreted.
It caps source files at 64 MiB, panorama width at 4096 pixels, and output
face size at 1024 pixels. It rejects incomplete scanlines, wraps longitude,
and clamps latitude when bilinearly sampling the source. World −Z faces the
panorama center, +X points right, and +Y points up. Samples above 65504 are
clamped to the largest finite half-float value. Call `waitForPending()`
before assigning the texture to a scene.
[Asset system](../src/engine/starlight/asset/AssetSystem.cpp) ·
[Panorama loader](../src/engine/starlight/asset/loaders/HdrPanoramaLoader.cpp)

The HDR loader can also bake diffuse irradiance from the decoded linear
panorama. It weights samples by spherical texel area and stores three bands
of cosine-convolved spherical harmonics as nine RGB coefficients in world
space. This CPU operation shares the cubemap loader's RGBE validation and
orientation. [Panorama loader](../src/engine/starlight/asset/loaders/HdrPanoramaLoader.cpp) ·
[Irradiance coefficients](../src/engine/starlight/renderer/lighting/DiffuseIrradiance.hh)

`AssetSystem::loadEnvironmentMap(path)` decodes the panorama once and returns
its diffuse irradiance and a texture reference for the queued radiance cube.
The material demo uses both results. Its lighting toggle changes the scene's
diffuse irradiance while leaving the visible skybox in place.
[Asset system](../src/engine/starlight/asset/AssetSystem.cpp) ·
[Environment map](../src/engine/starlight/asset/EnvironmentMap.hh) ·
[Material demo](../src/sandbox/demo/MaterialDemo.cpp)

The lantern and material demos project a 1K copy of *Industrial Sunset
(Pure Sky)* onto 256-pixel cube faces. The bundled HDRI is distributed under CC0.
[Sandbox skybox setup](../src/sandbox/demo/SkyboxAssets.cpp) ·
[Bundled HDRI](../assets/skyboxes/industrial_sunset_puresky_1k.hdr) ·
[Poly Haven asset](https://polyhaven.com/a/industrial_sunset_puresky) ·
[Poly Haven license](https://polyhaven.com/license)

## CPU scene instances

`Scene::setDiffuseIrradiance()` copies the nine world-space coefficients.
`clearDiffuseIrradiance()` resets them to zero. The request builder snapshots
the coefficients along with the scene and the forward lighting planner packs
them into the `diffuseIrradiance` parameter block as nine four-float values.
[Scene](../src/engine/starlight/scene/Scene.cpp) ·
[Forward lighting](../src/engine/starlight/renderer/lighting/ForwardLighting.cpp)


The scene holds one background. `Scene::setSkybox()` takes a published color
cubemap, sampler, graphics shader, and an indexed fullscreen triangle whose
position input supplies two clip-space coordinates. The scene retains those
assets. `clearSkybox()` restores the clear background. The request builder
copies the skybox asset references when `setScene()` captures the scene and reads the
current published handles at build time. Retain the assets through
submission acceptance.
[Scene API](../src/engine/starlight/scene/Scene.hh) ·
[Render request builder](../src/engine/starlight/scene/RenderRequestBuilder.cpp) ·
[Texture retirement](renderer-messaging.md)

[`Scene`](../src/engine/starlight/scene/Scene.hh) owns the
[ECS registry](../src/engine/starlight/scene/ecs/Registry.hh), which tracks live
entity IDs and their components. `createEntity()` returns the registry's handle
for a new empty entity. `addModel()` creates one with a strong `ModelRef` and a
finite `Transform`. Scene supplies validation for transforms and model
references. The model-only `setTransform()` helper edits an existing transform.
Different entities can share an immutable model, including its authored node
hierarchy.

`Entity` is a copyable, scene-qualified handle with a weak registry reference.
IDs increase within the scene, with zero reserved and removed IDs kept retired.
Destroying an entity releases its components and invalidates its handles.
Handles also expire when the scene is destroyed. Scene and component access
are confined to the owning engine thread.

Games can also use their own unqualified, copyable C++ value types as
components, provided they can be stored in `Result<T>`. The registry creates a
typed pool per scene on the first add of a component type. Reads and queries
can check types before a pool exists.
Component copies, moves, and destruction run on the owning engine thread.
Keep those value operations independent of scene mutation.

`add<T>()` requires an absent component. `set(const T&)` requires a present
component and copies the input into registry storage. Both apply engine
component validation before changing storage. `read<T>()` returns an owned
component value or an error. A live entity with no such component reports
`componentNotFound`. An invalid handle reports `invalidArgument`.
`remove<T>()` reports whether a component was present. A copied model component
keeps its `ModelRef` alive. `get<T>()` borrows a const reference and checks that
the entity is live and the component exists. `find<T>()` returns a checked
const pointer, with a successful null result for a missing component on a
live entity. Use borrowed values before modifying or destroying the scene.

`entitiesWith<Ts...>()` returns matching handles in creation order. It
captures membership while later reads observe current values. A const scene
yields read-only handles. Render extraction uses `get<T>()` for required
components and copies data into the request.

`entity.transaction(callback)` provides a callback-scoped `EntityWriter` with
`add<T>()`, `set()`, and `remove<T>()`. It stages changes for that entity in
call order. Scene and entity reads during the callback still see committed
values. When the callback returns, the registry installs the staged
component nodes together. A validation or component-presence error, an
exception escaping the callback, a reentrant mutation attempt in the same
scene, or scene destruction discards the staged edit. The transaction reports
the first writer error. Callback exceptions propagate to the caller.
[Transaction interface](../src/engine/starlight/scene/ecs/Registry.hh) ·
[Commit path](../src/engine/starlight/scene/ecs/Registry.cpp)

`addPointLight()` creates an entity with a `PointLightComponent` and a
`Transform`. The component owns validated color, intensity, range, and shadow
intent. The transform's translation supplies the world position.
`setPointLightPosition()` edits that translation and reports
`componentNotFound` when the light entity has no transform. An entity carrying
both a model and a point light uses the same transform for both. Removing a
model or light component leaves the other attached.

`addDirectionalLight()` creates an entity with a `DirectionalLightComponent`.
The component owns an immutable copy of the light's world-space direction and
intensity. Validation rejects nonfinite inputs, a zero direction, and negative
intensity. Both creation helpers return checked `Entity` handles.
[Scene light components](../src/engine/starlight/scene/Scene.hh) ·
[Directional light validation](../src/engine/starlight/renderer/lighting/DirectionalLight.cpp)

`RenderRequestBuilder::setScene()` captures one scene and replaces any prior
scene snapshot. It collects entities with both `Transform` and
`ModelComponent` into model draws in creation order. It also joins `Transform`
and `PointLightComponent` to copy point lights and retains the immutable light
for each `DirectionalLightComponent`.
Explicit draws follow the scene's models. Later scene edits and removals
affect subsequent snapshots. The renderer receives draw and light values
without entity IDs. The builder retains
collected model references through preparation. Keep the builder or another
owner alive through submission acceptance. [Request builder](../src/engine/starlight/scene/RenderRequestBuilder.cpp)

## Procedural geometry

[`ProceduralGeometry::cube()`](../src/engine/starlight/geometry/ProceduralGeometry.cpp) returns owned CPU
`GeometryData` for a unit cube centered at the origin, spanning `-0.5..0.5` on
each axis. It uses 24 `Vertex3` vertices: each face has four independent vertices
with a flat outward normal and UVs covering `0..1`. Each face occupies six
consecutive `u32` indices (two counterclockwise triangles when viewed from
outside), giving 36 indices in total. The helper uses the typed builder and has
no asset-system or renderer dependency beyond shared layout value types.

[`ProceduralGeometry::sphere()`](../src/engine/starlight/geometry/ProceduralGeometry.cpp)
returns a unit-radius sphere centered at the origin. Its `Vertex3` vertices
have smooth outward normals and latitude-longitude UVs with a duplicated seam.
The sandbox's [material scene](../src/sandbox/MaterialScene.cpp) uploads it
once and shares the geometry across its three surfaces.

## Validation and creation

[`RendererResourcePool`](../src/engine/starlight/renderer/frontend/RendererResourcePool.cpp)
validates uploads before allocating device buffers:

- A nonempty single-stream layout with explicit stride and per-attribute
  location, type, and byte offset. Only `f32_2x1`, `f32_3x1`, and `f32_4x1`
  are supported; other types are rejected before buffer allocation.
- Unique locations in `0..15`, a positive stride of at most 2048 bytes, and
  four-byte-aligned stride/offsets. Each attribute must fit within the stride.
- Positive vertex/index counts, with complete triangles.
- Vertex bytes matching the explicit layout stride and vertex count, including
  padding.
- Exactly `indexCount` native `u32` indices, all below `vertexCount`.

Validation runs in order: layout and counts, byte sizes, then index bounds.
Byte-size checks avoid multiplying an untrusted vertex count by the stride.
Indices are read with `memcpy`, without alignment assumptions about byte storage.
[`VertexLayout`](../src/engine/starlight/renderer/core/ShaderDataLayout.hh)
describes physical storage independently of the shader's required location/type
pairs. Frame acceptance checks that every required input is supplied with the
same type; additional geometry attributes are allowed. Attribute array order
does not determine byte offsets or locations.

[`Vertex3::layout()`](../src/engine/starlight/geometry/Vertex.cpp) uses
`sizeof(Vertex3)` and `offsetof` for position/normal `float3` fields and `float2`
texture coordinates. The upload builder requires trivially copyable vertex
types; their byte size must match the explicit stride. It copies struct bytes
without repacking; callers must describe the member offsets correctly.

Buffer creation errors preserve their original error categories and messages.
Scope guards release created buffers if the second allocation, metadata copying,
or primitive registration fails. Ownership transfers to the primitive pool after
both buffers and their record are created.

## Draw sections

[`PrimitiveDraw`](../src/engine/starlight/renderer/core/Primitive.hh) pairs a
non-owning primitive handle with an optional `IndexRange`. `RenderItem` and
`PrimitiveBatchDraw` store these selections; the request builder copies them into the
owned request. Omitting the range draws the whole primitive:

```cpp
.primitives = {{.primitive = handle}}
// Select the second triangle from the same upload:
.primitives = {{.primitive = handle, .indexRange = IndexRange{3, 3}}}
```

`firstIndex` and `indexCount` are measured in index elements, not bytes.
[`Primitive::resolveIndexRange()`](../src/engine/starlight/renderer/frontend/RendererResourcePool.cpp)
requires a positive count, both values divisible by three, and a range inside
the uploaded index count. Bounds checks use subtraction to avoid overflow.
[`Renderer::submit()`](../src/engine/starlight/renderer/frontend/Renderer.cpp)
rejects invalid ranges before accepting a frame. Explicit zero counts are
invalid; they do not mean the whole primitive. Indices still address the full
uploaded vertex array; range selection does not rebase them.

Different primitive batch draws can reference different ranges of one primitive.
Selections do not allocate or own buffers. The renderer resolves each range and
passes an `IndexedDrawDescription` with named `indexCount`, `firstIndex`, and
`instanceCount` fields through `RenderPassEncoder::drawIndexed()`. The first index
defaults to zero and the instance count to one. Metal adds the first index's byte
offset to the bound index-buffer offset.

## Release and accepted frames

The [asset store](../src/engine/starlight/asset/AssetStore.hh) requests release
from `update()` after the last caller reference disappears. Pending creations
remain tracked until their result can be collected and released.

[`Renderer::destroyPrimitive()`](../src/engine/starlight/renderer/frontend/Renderer.cpp)
drains accepted pending frames, waits for GPU idle, then destroys both buffers
and removes the primitive record. Later submissions with that handle fail
acceptance validation; repeated destruction has no effect. This is the same
blocking retirement approach used for shaders, textures, and samplers.

## Checks

[`AssetSystem.test.cpp`](../src/engine/tests/asset/AssetSystem.test.cpp) checks
shared model/mesh/geometry/material ownership, hierarchy composition, multiple
uploads and sections, per-instance snapshots, mixed draw order, mesh validation,
owned upload bytes, readiness,
last-reference cleanup, shutdown, invalid uploads,
partial allocation errors/exceptions, stale handles, rejected creation commands,
and accepted-frame release ordering. The
[`allocation tests`](../src/engine/tests/asset/AssetAllocation.test.cpp) inject
allocation failures through geometry registration and verify that every accepted
creation is eventually released.

Reflection tests cover float2/3/4 inputs. Geometry upload tests check mixed packed
attributes and rejection of unsupported formats/invalid layouts before allocation.
Renderer tests check shader input subsets, incompatible inputs, and separate
cached pipelines for different physical layouts. Range tests cover invalid and
overflowing selections, two materials/views sharing one buffer pair, copied
request selections, and accepted sections finishing before primitive retirement.
[`MetalGeometry.test.cpp`](../src/engine/tests/renderer/MetalGeometry.test.cpp)
checks fallible native format conversion and renders padded float3/float2/float4
attributes with nonconsecutive locations through the production Metal descriptor
helper into a pixel for readback. It selects differently colored indexed sections
with both a nonzero buffer binding offset and first index. The rendering test
skips without a Metal device.

[`Cube.test.cpp`](../src/engine/tests/geometry/Cube.test.cpp) checks dimensions,
counts, face normals, UV coverage, index bounds, and outward triangle winding.
[`Sphere.test.cpp`](../src/engine/tests/geometry/Sphere.test.cpp) checks radius,
normals, the UV seam, index bounds, and outward triangle winding.

[`Model.test.cpp`](../src/engine/tests/asset/Model.test.cpp) checks node snapshots,
grouping nodes, multiple roots, parent ordering and non-finite local matrices.
Model draw tests in `AssetSystem.test.cpp` cover nested noncommuting transforms,
instance snapshots, shared asset retention, duplicate transform rejection and
composition overflow.

[`Scene.test.cpp`](../src/engine/tests/scene/Scene.test.cpp) checks stable scene
identity, stale handles, ordered query membership, checked edits, shared
model retention, and game-defined components and replacement failures.
`AssetSystem.test.cpp` checks collecting a scene, editing/removing its entities,
and submitting the retained snapshot before resource retirement.
[`AssetAllocation.test.cpp`](../src/engine/tests/asset/AssetAllocation.test.cpp)
injects allocation failures during model creation and checks that the scene
retains its prior entities and no staged model reference.
