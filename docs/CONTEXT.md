# Renderer language

These terms describe the implemented renderer. For behavior and source links,
see [Renderer messaging](renderer-messaging.md) and [Shader pipeline](shader-pipeline.md).
Follow the [knowledge maintenance policy](README.md#maintaining-knowledge-nodes):
no ADRs, and update definitions from code during development.

## Language

**Render request**:
A scene, views, and clear color submitted together for rendering.
Acceptance is distinct from completion of the frame on the GPU.

**Render item**:
A collection of primitive draw selections drawn with one shader in a scene.

**Geometry data**:
Owned CPU vertex/index bytes, layout, and counts. It can be constructed without
an asset system or renderer instance and is copied when submitted for upload.

**Primitive**:
Uploaded vertex and index data with the vertex layout and draw count needed to
draw it. It is distinct from the asset-level mesh declaration.

**Primitive draw**:
A non-owning selection of an uploaded primitive with an optional index range.
An absent range selects all indices. Several selections can share one primitive.

**Index range**:
A first index and positive index count selecting complete triangles from an
uploaded primitive. Both values count index elements, not bytes.

**Geometry reference**:
A strong reference to an immutable, centrally stored geometry asset backed by
one renderer primitive. Copies share ownership; release follows the asset update.

**Render target**:
The destination selected by a view. Surface destinations are implemented;
the declared texture destination is not implemented.

**Shader description**:
Compiled shader bytes and metadata describing entry points, vertex inputs,
reflected uniforms, and resource tables.

**Shader reference**:
A strong reference to a centrally stored engine-thread shader asset. Copies
share identity; `reload()` replaces its renderer backing after success. The
reference exposes readiness, errors, a fallible handle, and publication version.

**Texture reference**:
A strong reference with the same lifecycle as a shader reference. `replace()`
supplies complete pixels/dimensions for a new renderer backing; it does not
resample or mutate the existing renderer texture.

**Sampler reference**:
A strong reference to an immutable sampler asset created from filtering and
addressing settings. Its lifecycle is independent of texture references;
materials pair their renderer handles.

**Asset update**:
The engine-thread operation that collects creation results, publishes successful
replacements, and requests retirement of superseded or unreferenced resources.
CPU asset references and renderer handles have separate lifetimes.

**Shader resource dependencies**:
The textures and samplers that a submitted frame might access, including
candidates selected indirectly by the GPU.

**Resource table index**:
A texture or sampler's logical location in its corresponding shader-visible
table. A CPU handle also carries a generation to distinguish successive resources
that occupy the same index.

**Shader parameter block**:
A named block of bytes supplied for a draw item or render view, matching a compiled shader's
reflected parameter name and size.

**Material**:
A shared read-only CPU object retaining shader/texture/sampler asset references,
reusable named blocks and captured renderer handles. Rebuild after successful
asset replacement. `MaterialRef` shares this object without copying its blocks.

**Primitive batch draw**:
A CPU description of primitives and draw-specific parameters/dependencies,
with a strong material reference retained through request preparation.

**Render request builder**:
Collects owned draw descriptions and view settings. At build time it reads
retained materials, checks captured resource versions, combines parameter blocks and dependencies, and produces an
owned render request with no material references. Shader compatibility is checked
at renderer acceptance.

**Mesh**:
A shared read-only CPU collection of geometry sections and their material
references. Parts retain geometry assets and optional index ranges; meshes
contain no instance transform. See [`Mesh`](../src/engine/starlight/asset/Mesh.hh).

**Mesh draw**:
A retained mesh reference and copied per-draw parameters. Request building
expands each part into a renderer item, using that part's material and geometry.

**Model**:
A shared read-only array of named nodes with parent indices, local matrices and
optional shared meshes. Parents precede children; roots have no parent and
grouping nodes have no mesh. See [`Model`](../src/engine/starlight/asset/Model.hh).

**Model draw**:
A model reference, instance matrix and extra parameters. Request preparation
composes node world matrices and generates the engine's `transform` blocks before
expanding mesh parts into renderer items.

**CPU scene**:
A mutable collection of model instances and lights. Model instances carry shared
model references and world matrices. Scene-local entity IDs identify models and
point lights independently of their array positions.
See [`Scene`](../src/engine/starlight/scene/Scene.hh).

**Scene collection**:
`RenderRequestBuilder::addScene()` copies instance inputs into retained model
draws and point-light values into the request builder. Each collection captures
the CPU scene's state at the time of the call.
