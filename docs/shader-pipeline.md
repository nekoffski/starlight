# Shader pipeline

This node records implemented behavior, under the
[knowledge maintenance policy](README.md#maintaining-knowledge-nodes): no ADRs;
update descriptions from code as development changes it.

## Compilation and loading

[`bin/compile_shaders.sh`](../bin/compile_shaders.sh) compiles Slang sources in a
supplied directory to `metallib` on macOS or SPIR-V (`spirv_1_5`) on Linux/the
script's Windows shell branches, with adjacent `<compiled-file>.json` reflection.
The script explicitly selects column-major matrix layout to match GLM.
It is separate from Makefile builds. Metal compilation requires the Xcode Metal
Toolchain; script target branches do not establish engine backend support.

[`AssetSystem`](../src/engine/starlight/asset/AssetSystem.cpp) resolves shader
paths under the configured assets directory.
[`ShaderLoader`](../src/engine/starlight/asset/loaders/ShaderLoader.cpp) reads
compiled bytes and reflection into
[`ShaderDescription`](../src/engine/starlight/renderer/core/Shader.hh). The
renderer receives that value through a command, independently of asset wrappers.

Loading uses [`kc::FileSystem`](../external/kcore/include/kcore/io/FileSystem.hh)
for path checks and binary/text reads, and kcore's JSON parser for reflection.
Missing files and invalid JSON return kcore error codes; shader reflection layout
errors use Starlight's `shaderParsingError` category entry.

The loader delegates decoded JSON to the internal
[`ShaderReflection::parse()`](../src/engine/starlight/asset/loaders/ShaderReflection.cpp)
function. The parser performs no file I/O and returns a dedicated
[`ShaderReflection`](../src/engine/starlight/asset/loaders/ShaderReflection.hh)
value containing entry points, vertex layout, uniforms, and resource tables. The loader
uses `kc::startPipeline()` with `then` for reading, JSON decoding, and reflection
parsing. It reads bytecode before reflection, observes the parsed vertex layout
with `inspect`, then uses `transform` to assemble a complete `ShaderDescription`.
Each chain stops at its first error. The reflection parser handles entry points,
vertex inputs, parameter blocks, and resource arrays independently. JSON access/conversion
errors are translated at the parser entry point; semantic checks return `Result`
errors. Allocation failures are not classified as invalid reflection.

`entryPoints` is required and must be an array. `globalScope` and its `parameters`
may be absent, but must be an object and array respectively when present.
Unknown fields are ignored. Bound vertex inputs require two/three/four-element
`float32` vectors; unbound inputs are skipped. Numeric layout values must be
non-negative integers within `u32` range; fractional and oversized values are
rejected. Parameter-block names must be nonempty and unique, and entry-point
names must be nonempty.

## Reflection and supported blocks

The loader maps each stage to its entry-point name in
`ShaderDescription::entryPoints` and rejects duplicate stages as
`shaderParsingError`. Vertex inputs with bindings become owned `VertexInput`
location/type pairs in `ShaderDescription::vertexInputs`.
Locations come from reflection's binding indices, must be unique, and must be
less than `maxVertexAttributes` (16). Semantic names are not retained. Only
`float32` vectors of two/three/four elements are parsed; these requirements do
not prescribe the geometry's stride or offsets.

Global parameters support constant buffers and parameter blocks containing
ordinary data, or blocks containing arrays of sampled 2D color textures,
sampled `TextureCube<float4>` color textures,
sampled 2D and cube depth textures, and samplers.
The loader validates names, counts, and nested layout fields and rejects
unsupported/malformed resource layouts as `shaderParsingError`. Arrays of
ordinary uniform values and blocks mixing data with resource arrays are not
supported by this parser.

Include [`sampled_depth.slangh`](../assets/shaders/sampled_depth.slangh) and
declare `[SampledDepth]` on a Slang array of `DepthTexture2D` or
`DepthTextureCube` entries. Entries are read-only, single-sampled textures
with scalar float samples. The loader uses the attribute and the reflected
texture shape to select the depth array kind. Metal routes textures by their
native type and pixel format and uses the same handle ID as the array index.
[Reflection parser](../src/engine/starlight/asset/loaders/ShaderReflection.cpp) ·
[Metal binding](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)

[`ShaderUniform` and `ShaderResourceTable`](../src/engine/starlight/renderer/core/ShaderDataLayout.hh)
retain reflected sizes/locations, including resource array counts, offsets,
strides, and bindings. These values belong to the compiled target: the same
Slang shader produces Metal byte offsets/buffer slots and different SPIR-V
descriptor bindings/groups. They are not interchangeable layouts.

Missing resource-array byte offsets, strides, and descriptor indices default to
zero. Descriptor-only layouts can have zero uniform byte size; Metal-specific
layout/residency checks remain in the backend. The
[`parser tests`](../src/engine/tests/asset/ShaderReflection.test.cpp) exercise
these Metal/SPIR-V differences directly from JSON, while the
[`loader test`](../src/engine/tests/renderer/Textures.test.cpp) covers files,
bytecode, JSON decoding, and reflection together.

Callers provide named `ShaderParameterBlock` byte arrays, matched against the
shader's reflected names and sizes. They must pack bytes for the compiled
target. `LayoutHelper` sums value sizes; it is not a portable uniform-layout
packer. `ShaderParameterBlock::fromValue(name, value)` copies a trivially copyable
C++ value into an owned block; it does not repack fields or transpose matrices.
The demo's padded four-`uint` draw block is 16 bytes. The stock transform block
contains two `float4x4` matrices and occupies 128 bytes on Metal and SPIR-V.

## Transform matrices

Model draw preparation supplies a named `transform` block per draw. It packs
[`TransformParameters`](../src/engine/starlight/renderer/core/TransformParameters.hh)
with `modelToWorld` at byte 0 and `normalToWorld` at byte 64. The stock shader
[declares the same layout](../assets/shaders/transform.slangh). A separate `view`
block contains `worldToView` and `viewToClip` from the [camera](camera.md).
The [vertex shader](../assets/shaders/textured.slangh) computes
`projection * view * model * position` with nested `mul(matrix, vector)` calls.
Both blocks use GLM's column-major storage, matching shader compilation.
The sandbox replaces the cube's object matrix with a tilted-axis rotation and
uniform scale, and copies matrices from the orbit-controlled camera into its
`RenderView` each frame. The forward path packs the matrices into a view block
owned by the queued frame. UV coordinates come from the vertex texture-coordinate
attribute.

This path establishes 4x4 matrix transfer. Other aggregate layouts still need
caller-supplied padding compatible with target reflection; there is no automatic
uniform packing. The camera's two-matrix block is 128 bytes on Metal and SPIR-V;
the single object matrix is 64 bytes. The renderer's opaque pass selects depth
testing and writes independently of matrix calculation.

## CPU materials and draw preparation

[`ShaderRef::handle()`](../src/engine/starlight/asset/Asset.hh) exposes the
currently published shader handle. An empty reference returns an error; initial
creation reports not-ready until asset update publishes it. Pending or failed
replacement preserves the previous handle. Successful replacement publishes a
new handle; existing materials and request bytes must be rebuilt explicitly.

`MaterialRef` shares a read-only [`Material`](../src/engine/starlight/asset/Material.hh).
Materials retain shader/texture/sampler references and blocks from `MaterialDescription`.
`Material::create()` constructs materials from descriptions and requires published
assets. Use and lifetimes remain engine-thread confined.
Materials store no reflected shader layout. The backend shader description is
the authoritative metadata for the created shader. `ShaderDescription::validateParameterNames()` rejects
empty or duplicate parameter names; renderer creation calls it before the device.

[`MaterialBuilder`](../src/engine/starlight/asset/MaterialBuilder.hh)
sets the shader through `withShader(shader)` and collects named blocks and
texture/sampler bindings. `build()` delegates to `Material::create()` and
requires a published shader reference. Each build copies an independent material
value; extending the builder does not change earlier materials. The typed
`addParameter()` overload uses `ShaderParameterBlock::fromValue()` without
repacking data.

`withBaseColorTexture(texture, sampler)` uses the engine's textured shader contract.
It records a named texture/sampler binding in `MaterialDescription::textureBindings`.
Build resolves each binding before deriving its 16-byte index block and resource
dependencies. This collection is the only source of texture/sampler ownership.
Explicit parameter blocks remain available for custom shader data.

`withBaseColor(color)` sets the stock shader's `baseColor` block to one
`Vec4f` multiplier for the sampled RGBA value. Repeated calls on a builder
replace its pending color. The stock textured shader requires both the texture
binding and the color block. Use `Vec4f{1.0f}` for the texture's original color.

For the stock [metallic–roughness shader](../assets/shaders/metallic_roughness.slang),
provide the existing base-color texture, sampler, and linear tint along with
the 32-byte `surface` block. The first two floats hold perceptual roughness
and metallic in `[0, 1]`. Metallic zero is a dielectric with neutral specular
reflection. Metallic one uses base-color-tinted specular reflection and has no
diffuse lobe. Intermediate values mix the two responses. The stock shader
writes opaque alpha and evaluates a directional light and a point light.
Register its [shadowed variant](../assets/shaders/metallic_roughness_shadowed.slang)
as the receiver in `ForwardShadowSettings` to enable directional shadowing.

The second 16-byte slot holds `emissiveRadiance` as linear RGB plus padding.
Supply finite, nonnegative RGB values. Values above one reach the HDR scene
color through the HDR path. Both shader variants add emission after lighting
and shadow visibility, so an emissive surface can stay bright in shadow. The
field defaults to zero. Scene lights supply illumination on nearby geometry.

```cpp
const MetallicRoughnessParameters surface{
    .perceptualRoughness = 0.35f,
    .emissiveRadiance = {2.0f, 0.5f, 0.1f},
};
auto material = MaterialBuilder{}
    .withShader(shader)
    .withBaseColorTexture(texture, sampler)
    .withBaseColor(Vec4f{1.0f})
    .addParameter(Str{MetallicRoughnessParameters::blockName}, surface)
    .build();
```

[`MetallicRoughnessParameters`](../src/engine/starlight/renderer/lighting/MetallicRoughnessParameters.hh)
defines the stock shader's CPU layout in `renderer/lighting`. Materials pass
it through the existing named parameter interface. The
[BRDF](../assets/shaders/lighting/metallic_roughness.slangh)
uses Lambertian diffuse, GGX distribution, height-correlated Smith visibility,
and Schlick Fresnel, with a minimum evaluated roughness of `0.045`. It evaluates
in view space using the stock `view` block. Use rigid right-handed view matrices
with a standard perspective or orthographic projection. This lets perspective
view directions converge at the eye while orthographic directions stay parallel.

`withShadowCasting()` opts a material into casting shadows. The setting
defaults to off. The request builder copies the setting from the material into
each render item alongside the shader handle and parameter blocks. This
captures casting intent for the draw. The configured forward path selects
casters whose color shaders are registered for the shared rigid depth program.
[Forward shadow preparation](renderer-design.md#recording-a-request)

Materials expose read-only access to their shader reference, parameters, and
casting setting. The request builder composes them with draw inputs.

[`RenderRequestBuilder`](../src/engine/starlight/scene/RenderRequestBuilder.hh)
starts empty and collects views, a clear color, and `PrimitiveBatchDraw`
descriptions through `addView()`, `setClearColor()`, and `addDraw()`.
The builder owns the
primitive handles, draw/view parameter bytes, and dependency declarations it collects;
changing or destroying the original draw description does not change them.
Primitive batch draw descriptions retain a `MaterialRef`; the original caller can release
its copy after adding the draw. Their primitive handles and extra draw/frame
dependencies remain non-owning and require separate owners through acceptance.
`addMesh()` collects a `MeshDraw`, retaining a shared mesh and all its geometry
and materials. Build expands its parts in insertion order into the same material
preparation path; per-draw blocks apply to each part. See [CPU meshes](geometry.md#cpu-meshes).
`addModel()` retains a shared model hierarchy and composes its node matrices with
an instance matrix, generating a `transform` block per mesh-bearing node before
mesh expansion. See [CPU models](geometry.md#cpu-models).
`setScene()` captures the model instances from one scene. The builder retains
those model references and their instance transforms through later edits or
removals. A further `setScene()` call replaces the snapshot. Explicit draws
follow the scene's models. See [CPU scenes](geometry.md#cpu-scene-instances).

`build() const` returns `Result<RenderRequest>`, rejecting null or stale materials.
It combines material and draw blocks; views remain separate. Building
does not validate shader compatibility or query the renderer. Repeated builds
read current material values without changing previously built requests.

[`RenderRequestBuilder::build()`](../src/engine/starlight/scene/RenderRequestBuilder.cpp)
merges material and draw dependencies into the item's `sampledResources`.
It also adds those handles to the frame list, deduplicating complete handles
including their generations. Callers with raw draw items can construct a
`RenderRequest` directly for renderer validation.
[`ShaderResourceDependencies::mergeWith()`](../src/engine/starlight/renderer/core/Texture.cpp)
merges into the destination in place, removes duplicates using temporary hash
sets, and preserves first-seen order. Source lists remain unchanged.
The resulting request owns all bytes and dependencies and uses the existing
submission path; there are no material commands or GPU material handles.
Request assembly belongs to the CPU scene module; the material module has no
dependency on render requests. A successful build does not prove GPU resource
liveness or renderer acceptance. [Acceptance and recording](../src/engine/starlight/renderer/frontend/Renderer.cpp)
combine each item's material/draw blocks with the view blocks declared by that
item's shader. A view can supply camera data to multiple shaders.
`ShaderParameterValidator::validateAll()` checks
the selected list directly against reflection. Unknown item blocks, missing or
wrong-sized required blocks, and overlapping names reject acceptance. View block
names must be unique even if no item reads them. Requests without views require
complete item blocks. Recording checks backend-native binding restrictions.

Parameter validation does not inspect fields, pack bytes, transpose matrices or infer
resource dependencies. Declarations must include every resource that parameter
bytes might select, including indirect candidates.

Scope comes from where blocks are supplied: the demo's `draw` texture-index
block belongs to its material, `transform` is supplied per draw and `view` per
render view. Block names do not prescribe scope; overlapping names are errors.

Materials retain assets, not superseded GPU versions. Keep owners through
submission acceptance and release them before asset shutdown. Geometry needs separate owners.
Backend validation still checks live resources and actual bindings. Previously accepted frames retain
the shader, texture, sampler, and primitive retirement guarantee described in
[Renderer messaging](renderer-messaging.md). Replacing a material value affects subsequent
preparation; existing requests retain their captured values. Using a replacement
shader requires constructing a material with that shader's handle.

## Mixed resource binding

[`textured.slangh`](../assets/shaders/textured.slangh) declares a
`ParameterBlock<Resources>` with arrays of 64 textures and 64 samplers, and a
separate `ConstantBuffer<DrawParameters>`. Draw parameters select table entries
by logical resource index. This is bounded indexed resource access, rather than
an unlimited descriptor heap. CPU materials prepare these same blocks and
dependencies; they do not change native resource-table binding.

[`RenderItem`](../src/engine/starlight/renderer/frontend/RenderScene.hh) holds
named parameter bytes and declares the texture/sampler handles to bind for
its draws. The whole frame declares the union, including indirect candidates.
See [Renderer messaging](renderer-messaging.md) for retention and caller duties.
Uploaded color textures are immutable and have one mip level.
`TextureUploadData` defaults to 2D `rgba8unorm` for linear bytes. Choose
`rgba8unormSrgb` when 2D RGB bytes are sRGB-encoded. Metal decodes RGB before
filtering and keeps alpha linear. A cube upload uses linear `rgba16float`
and six equal square faces packed in `CubeFace` order (+X, −X, +Y, −Y, +Z, −Z).
Each face starts with its top row. Metal uploads all six slices before
publishing one texture handle. Asset replacement preserves texture shape.
The base-color material builder requires a 2D texture.
Samplers independently select nearest/linear filtering and repeat/clamp
addressing. [Upload contract](../src/engine/starlight/renderer/core/Texture.hh) ·
[Metal upload](../src/engine/starlight/platform/metal/MetalResourcePool.cpp) ·
[Cube readback](../src/engine/tests/renderer/MetalColorCube.test.cpp)

A draw can declare a texture kind requirement for a sampled dependency.
Frame acceptance checks the live handle's kind and that the shader's
matching arrays cover its index and the indices of its declared samplers.
Metal resolves 2D color, cube color, 2D
depth and cube depth independently when populating the reflected arrays.
[Frame validation](../src/engine/starlight/renderer/frontend/Renderer.cpp)

Renderer-owned depth textures use the same indexed binding. A depth cube
can be sampled by direction with an indexed sampler and explicit LOD zero.
See [depth attachments](renderer-design.md#depth-attachments-and-draw-state)
and the [Slang readback fixture](../assets/shaders/tests/indexed_depth_cube.slang).

[`MetalRenderPassEncoder`](../src/engine/starlight/platform/metal/MetalRenderPass.cpp)
coordinates resource validation, uniform binding, and resource-table binding
through standalone helpers in its implementation file. They validate block
counts, names, sizes, binding collisions, and table bounds, then write native
texture/sampler resource IDs into a fresh table byte snapshot using reflected
offsets/strides. Parameter and table bytes are copied through
Metal's `setVertexBytes`/`setFragmentBytes` at reflected buffer slots. Blocks are
limited to 4096 bytes; table counts are at most 64. Only declared textures are
marked resident for vertex/fragment reads. Indirect accesses to undeclared
resources violate the submission contract.

This path requires a Metal 3 device. Vertex geometry uses reserved Metal buffer
slot 30, the last Metal buffer binding, so Slang's low reflected shader slots
cannot overwrite geometry. `metalVertexBufferIndex` names that reservation and
`metalMaxInlineBufferSize` names the inline-byte limit. Binding locations,
resource IDs, and residency calls stay in the Metal backend. SPIR-V compilation
and reflection parsing do not constitute a working Vulkan backend.

## Diffuse environment lighting

Forward lighting supplies the engine-owned `diffuseIrradiance` block when a
shader declares it. The block contains nine `float4` values in real spherical
harmonic degree/order, with RGB coefficients and zero padding. Reserve this
name for the engine binding when using the stock metallic-roughness shaders.

Both stock variants evaluate the cosine-convolved coefficients along the
world-space normal and apply the Lambertian `1/pi` factor. They clamp negative
reconstruction to zero and multiply by the diffuse share of the base color.
This scene-linear contribution adds to direct light and emission. With zero
coefficients, the environment contributes zero.
[Forward lighting](../src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Shared metallic-roughness shader](../assets/shaders/lighting/metallic_roughness.slangh)

## Skybox shader

The skybox vertex shader sends a fullscreen triangle to clear depth and
generates a ray from its clip coordinates. The CPU derives ray coefficients
from the inverse projection and the linear part of the inverse view.
It checks two clip depths for a valid homogeneous projection and derives
directions without subtracting nearly identical world positions. Camera
rotations change the sampling direction. Perspective views yield diverging
rays and orthographic views yield parallel rays. Invalid unprojections fail
frame preparation.

The fragment shader normalizes the world-space ray and samples the reflected
color cube table at LOD zero. `skyboxView` carries a column-major matrix, and
`skyboxTextures` carries the texture and sampler indices in its first two
words. The shader outputs linear radiance with opaque alpha.
[Skybox draw factory](../src/engine/starlight/renderer/sky/SkyboxDrawFactory.cpp) ·
[Slang shader](../assets/shaders/sky/skybox.slang)

## Tone mapping

The renderer's post-process helper prepares a depth-disabled indexed fullscreen
draw. It reads a stored frame-local color texture at the matching pixel
coordinate and accepts a finite exposure multiplier in `[1/16, 16]`.
The first word of `sceneColorIndex` holds the scene texture index and the
first word of `bloomColorIndex` holds the bloom texture index. The first
two floats of `toneMapping` hold exposure and bloom strength. Each block
occupies 16 bytes. With bloom disabled, both indices refer to the scene
texture and the shader skips bloom sampling.

The shader maps NaN and negative channels to zero and positive infinity to
the largest finite half-float value. It applies exposure and the Khronos PBR
Neutral curve in float32 and writes linear SDR RGB with opaque alpha. The sRGB
surface encodes the output. [Pass preparation](../src/engine/starlight/renderer/postprocess/ToneMapping.cpp) ·
[Slang shader](../assets/shaders/postprocess/tone_mapping.slang) ·
[Khronos PBR Neutral](https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral)

The sandbox comparison uses an unlit linear ramp with values up to four.
Direct rendering clips values above one at the sRGB surface. The HDR output
stores those values in a floating-point attachment for the tone-mapping pass.
[Material demo](../src/sandbox/demo/MaterialDemo.cpp)

## Bloom filters

`prepareBloomFilter()` builds three ordered fullscreen passes from a stored
frame-color source. The extraction shader evaluates a soft threshold around
linear radiance 1.0 before averaging each 2×2 source footprint. It uses peak
RGB for thresholding and scales all three channels together. It sanitizes
input with the same finite-radiance helper as tone mapping.

The output uses the ceiling of half the source size on each axis. Partial
footprints average the texels they cover. A separable nine-tap blur uses
normalized binomial weights and clamps texel coordinates at the edges. Each
pass writes its own RGBA16Float target. The helper returns the final vertical
blur's frame-color ID for a later reader. The Metal readback test exercises
the filter passes through the render graph.
[Pass preparation](../src/engine/starlight/renderer/postprocess/Bloom.cpp) ·
[Extraction shader](../assets/shaders/postprocess/bloom_extract.slang) ·
[Blur shader](../assets/shaders/postprocess/bloom_blur.slang) ·
[Readback test](../src/engine/tests/renderer/MetalBloom.test.cpp)

`ForwardRenderPathBuilder::enableBloom()` configures the extract and blur
shaders and a finite strength in `[0, 1]`. The forward path schedules the
filter outputs before the final fullscreen draw, which bilinearly upsamples
the blurred color in normalized scene coordinates and clamps the taps at
the edges. It adds the result scaled by strength in scene-linear space
before applying exposure and PBR Neutral. With bloom enabled at zero
strength the filter passes still run and the final shader skips sampling
the blur. [Tone-mapping shader](../assets/shaders/postprocess/tone_mapping.slang)

## Device shaders and geometry

[`MetalShader`](../src/engine/starlight/platform/metal/MetalShader.cpp) loads a
Metal library and resolves functions by reflected entry-point name. Its copied
description supplies required vertex inputs. Color pipelines require vertex and
fragment stages and support BGRA8 and RGBA16Float color outputs. Depth-only
pipelines can use a vertex-only shader.
Pipeline identity includes the shader, attachment formats, and physical
`VertexLayout`. Each primitive selects a pipeline for its own layout.
Frame acceptance requires each
shader input's location/type to be present; unused geometry attributes are
allowed. Buffer-binding errors propagate before drawing.
[`MetalGraphicsPipeline`](../src/engine/starlight/platform/metal/MetalGraphicsPipeline.cpp)
builds vertex descriptors from explicit locations, byte offsets, and stride in
one reserved vertex buffer slot. It uses float2/3/4 formats; unsupported types
return an error instead of terminating during native conversion.

[`Vertex3`](../src/engine/starlight/geometry/Vertex.hh) has position and
normal `float3` fields and a `float2` texture-coordinate field. The
[sandbox demo](../src/sandbox/demo/ShadowDemo.cpp) uses the UVs in its cube geometry
and uploads a checkerboard from
[`asset/Texture.cpp`](../src/engine/starlight/asset/Texture.cpp).
Two CPU materials share the texture and sampler and supply warm and cool base
colors. Both meshes use the same upload from
[`ProceduralGeometry::cube()`](../src/engine/starlight/geometry/ProceduralGeometry.cpp).
Each cube supplies its own `transform` block.

The vertex shader transforms normals by the inverse transpose of the model
matrix's linear part. This keeps normals perpendicular to tangents under
non-uniform scale. Lit shading normalizes after interpolation and gives zero
directional diffuse contribution for a zero-length normal. The sandbox sets an
immutable `DirectionalLight` on its CPU scene. The forward path supplies
[`ForwardLightingParameters`](../src/engine/starlight/renderer/lighting/ForwardLightingParameters.hh)
to each opaque pass through the reserved `forwardLighting` block. Its first
three floats hold the unit world-space direction toward the light. The last
holds intensity. With zero scene lights all four floats are zero. The stock
lit shader declares the block and applies fixed ambient and directional diffuse
lighting. The sandbox's floor uses the shadow-receiving variant when the cube
casts a shadow. The unlit shader displays the cube's tinted texture. Both draw
in the opaque depth-tested pass.
[Forward path](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp) ·
[Lighting block](../assets/shaders/lighting/forward_lighting.slangh) ·
[Lit shader](../assets/shaders/simple.slang) · [Unlit shader](../assets/shaders/unlit.slang)

The stock caster and shadowed lit shaders share the column-major
`shadowView.worldToShadowClip` matrix. The position-only caster writes depth
from this view. The receiver projects its interpolated world position with the
same matrix and reads one texel using the table index in the first word of
`shadowDepth`, the graph's 16-byte depth binding. The comparison uses
0..1 depth with a fixed bias of 0.001. Positions outside the light's clip volume
are fully lit. Both receivers use the [shared depth lookup](../assets/shaders/lighting/shadow_sampling.slangh).
Occlusion suppresses directional diffuse in the legacy shader. In the
metallic–roughness shader it suppresses directional diffuse and specular.
The Metal readback test records both receiver variants through the render graph.
[Caster shader](../assets/shaders/shadow_caster.slang) ·
[Receiver shader](../assets/shaders/shadowed.slang) ·
[Readback test](../src/engine/tests/renderer/MetalStoredDepth.test.cpp)

### Point light

The stock metallic–roughness shaders read the 32-byte `forwardPointLight`
block. It packs world position and range in one `float4`, then linear RGB tint
and intensity in a second `float4`. The forward path supplies the block to
declaring shaders, with zero intensity for an empty point-light list. A point
light's intensity is its scene-linear strength at unit distance before the
range fade. The tint is in `[0, 1]` and range is a positive distance in world
units. [CPU packing](../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp)

The shader uses inverse-square attenuation, with a distance floor of `0.01`
and a squared quartic fade that reaches zero at range. A coincident light
contributes zero. The stock shadowed variant evaluates point and directional
visibility independently. Point lights cast shadows by default when the forward
path has point shadow settings. Set `PointLight::castsShadows` to `false` to
disable shadows for that light. The settings select a regular nearest,
clamp-to-edge sampler. An unavailable point map leaves the point contribution
visible.
[Shader attenuation](../assets/shaders/lighting/forward_point_light.slangh) ·
[Combined receiver](../assets/shaders/metallic_roughness_shadowed.slang) ·
[Forward configuration](../src/engine/starlight/renderer/frontend/ForwardRenderPath.hh)

## Engine-thread asset ownership

[`AssetSystem`](../src/engine/starlight/asset/AssetSystem.cpp) centrally stores
shader, texture, sampler, and [geometry](geometry.md) records.
[`ShaderRef`](../src/engine/starlight/asset/Shader.hh),
[`TextureRef`](../src/engine/starlight/asset/Texture.hh),
[`SamplerRef`](../src/engine/starlight/asset/Sampler.hh), and
[`GeometryRef`](../src/engine/starlight/asset/Geometry.hh) are strong, copyable
references to those records. `ShaderAsset` owns shader loading/reloading behavior;
`TextureAsset` owns texture creation/replacement behavior. Each receives a value
`RendererProxy` for submitting commands. Sampler initialization queues creation
through an injected proxy; immutable geometry initialization uses the existing
primitive creation command. References forward resource-specific
operations to their asset object. The store constructs references independently
of `AssetSystem`. References preserve logical asset identity across
renderer-resource replacement. Asset operations, reference copies, and
reference destruction belong to the constructing engine thread.
`TextureRef::isCube()` only reads shape, which is set before a reference is
returned. A worker can query it through a synchronized reference that stays
alive at the same address for the duration of the read.

`loadShader()` reads files and parses reflection synchronously, then queues
renderer creation. Cache keys remove `.` components while preserving `..`, so
parent traversal through symlinks retains its filesystem meaning. The supplied
path is used unchanged for binary/reflection loading and reloads. Repeated loads
with the same cache key share the registered record, including pending or failed
creation. The weak path index does not retain assets. `createTexture()` accepts complete
`TextureUploadData`; separate calls create distinct assets.
`createSampler()` accepts `SamplerDescription` and creates an immutable sampler
asset. Each call creates a separate logical asset, including identical
descriptions. Textures and samplers have independent lifetimes; material data
pairs their handles/indices, and one sampler can be declared by multiple materials.
File reads remain synchronous; image-file decoding is absent.

[`AssetRef`](../src/engine/starlight/asset/Asset.hh) exposes `handle()`,
`pending()`, `version()`, and `error()`. `handle()` returns a `Result`: empty
references are invalid, initial creation is `assetNotReady` until published,
and failed initial creation returns its error. `version()` starts at zero and
increments on every successful publication. `pending()` remains true until
`AssetSystem::update()` collects the renderer future, even if the render thread
has already completed creation. Per-asset creation errors are available on the
reference; `update()` reports errors submitting retirement commands.

`waitForPending()` blocks the engine thread until already queued renderer
creation/replacement commands complete, publishes their results through
`update()`, and waits for requested releases to execute. References can remain
alive during this wait. Per-asset creation errors remain on their references;
the wait reports renderer-command/cleanup errors. It also drains earlier accepted
frames through renderer flushes; it is not a general GPU-completion fence.
Thread checks use `log::expect` in Debug and Release builds.

`ShaderRef::reload()` rereads the original binary/reflection path.
Its resource object chains description loading, renderer creation submission,
and future adoption. A failure in loading or submission is recorded on the asset
and returned to the caller; exceptions propagate.
`TextureRef::replace()` supplies all new pixels and dimensions; it allocates a
new renderer texture rather than updating or resampling the old one. Both reject
overlapping operations with `assetBusy`. The old handle/version stays usable
while replacement is pending and after a failed replacement. Successful
publication updates all references to the new handle/version and queues the old
resource for retirement. A failed record can be retried through the same
resource-specific operation; loading its shared path alone does not retry it.

[`AssetRecord`](../src/engine/starlight/asset/Asset.hh) and
[`AssetStore`](../src/engine/starlight/asset/AssetStore.hh)
share future polling, publication, reference tracking, and cleanup across all
three resource types. `AssetRecord` keeps lifecycle state private and exposes
read-only status plus operations for polling and retirement. Resource-specific
operations register their renderer future with `adoptCreationFuture()`. The store is
typed by both asset and reference type: `create()` constructs and registers the
record before calling its private initializer. Constructors and initializers
are private to the stores; callers obtain registered references. Failed initial
setup rolls back empty records. The static reference factory rewraps cached
records, and its weak counterpart supplies the shader path index. Shader cache
storage is allocated before starting creation; assigning the resulting weak
reference requires no allocation. `AssetSystem` uses
explicit steps to update stores, wait for pending commands, and complete shutdown.
Updates attempt every store and every record even after a release submission
fails, then return the first error. Store errors are ordered shader, texture,
sampler, then geometry. Expired shader paths are pruned after those attempts.
When the store holds the record's last shared reference, `update()` retires its
renderer resources. `update()` requests release;
reference destructors do no renderer work. Records whose creation is still
pending remain registered until its result can be collected and released.
The store reads `nextRetiredHandle()`, submits its renderer release, and calls
`confirmReleaseSubmitted()` only after command acceptance. Failed submissions
retain their handle for a subsequent update. GPU retirement remains the
renderer's responsibility.
Before consuming a successful creation future, polling reserves space for the
previous handle's retirement. If allocation fails, the future and current
handle remain available for retry. Allocation exceptions propagate to the caller;
accepted creation remains owned by the store.
The asset system has no private polling thread or per-resource locks.

Renderer requests hold non-owning handles. CPU materials and builders retain
asset references; keep those owners through submission acceptance. After asset
replacement, callers must explicitly rebuild materials/parameter bytes and
unsubmitted requests that captured the previous handles; `version()` allows
callers to detect publication. Renderer requests contain no asset references.
Accepted frames are protected by renderer retirement, not CPU reference counts.

`shutdown()` requires every asset reference to be released, otherwise it returns
`assetInUse`. With the renderer still running, it uses `waitForPending()` to
collect queued creation results, release remaining resources, and wait for release
commands to execute. Successful shutdown is idempotent and rejects subsequent creation;
`update()` after shutdown does nothing. The destructor calls shutdown and
terminates with an error diagnostic if the lifetime contract is violated or
cleanup fails. Destroy scene/object references first, then assets, then rendering.
The [sandbox demo](../src/sandbox/demo/ShadowDemo.cpp) calls `waitForPending()` at
startup and retains both its scene assets and the extra shader references used
by its render path. The [host loop](../src/sandbox/DemoRunner.hh) calls
`Application::pump()` each frame and destroys the demo before the application.

## Checks

[`AssetSystem.test.cpp`](../src/engine/tests/asset/AssetSystem.test.cpp) uses a CPU
test device with the real renderer executor/command path to check path sharing,
symlink/parent traversal during loading and reload,
publication, replacements and errors, independent sampler/texture lifetimes,
last-reference cleanup, pending creation cleanup, failed retirement retry,
progress of later records after release rejection, and shutdown. It also checks pending-frame shader retirement, matching
pipeline cleanup, and stale shader rejection.
Compile-time checks reject direct construction of shader, texture, sampler, and geometry
implementations. The separate
[`allocation tests`](../src/engine/tests/asset/AssetAllocation.test.cpp) isolate
the allocation injector from other executables. They check replacement retry,
shader-cache setup failure, and allocation points through texture/sampler/geometry
creation, verifying that every accepted creation is released at shutdown.

[`AssetSystem.test.cpp`](../src/engine/tests/asset/AssetSystem.test.cpp) covers
shared material retention, request snapshots, readiness errors and replacement
checks through the real asset/renderer command path. [`Textures.test.cpp`](../src/engine/tests/renderer/Textures.test.cpp)
checks raw-request block errors and completeness for every item/view.
[`AssetSystem.test.cpp`](../src/engine/tests/asset/AssetSystem.test.cpp) checks
material assembly followed by submission validation, error replies without
recording, and rebuilding materials after shader replacement.
[`Textures.test.cpp`](../src/engine/tests/renderer/Textures.test.cpp) covers CPU
checkerboard output, owned column-major matrix copies, pending-frame retirement
order, and Metal/SPIR-V-style
reflection parsing and malformed-input rejection.
[`MetalTextures.test.cpp`](../src/engine/tests/renderer/MetalTextures.test.cpp)
uses a small independent MSL fixture to sample a checkerboard offscreen through
the production table encoder at nonzero indices and reject stale handles after
slot reuse. It uses CPU material preparation for its parameters and dependencies
and also binds a translated/scaled GLM matrix in the vertex stage
and checks both covered and cleared pixels to detect matrix-layout mistakes.
It skips when no Metal 3 device is accessible; it does not exercise
the sandbox's Slang-to-metallib compilation.
