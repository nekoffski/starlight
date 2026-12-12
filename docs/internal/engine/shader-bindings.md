# Shader bindings

## Reflection

The compile script emits a shader binary and target-specific reflection JSON.
The loader uses the metadata to identify shader stages, vertex input locations,
uniform blocks, and sampled resource arrays. Metal argument table offsets and
SPIR-V descriptor locations describe different target layouts.
[Compile script](../../../bin/compile_shaders.sh) ·
[Reflection parser](../../../src/engine/starlight/asset/loaders/ShaderReflection.cpp) ·
[Reflection tests](../../../src/engine/tests/asset/ShaderReflection.test.cpp)

## Parameter blocks

A named parameter block owns bytes. `fromValue()` copies the value as it is
laid out in memory. The stock `view` block carries `worldToView` and
`viewToClip`. The `transform` block carries `modelToWorld` and
`normalToWorld`. Each has two column-major float matrices and occupies 128
bytes. The vertex shader uses `mul(matrix, vector)`.
[Parameter block](../../../src/engine/starlight/renderer/core/ShaderDataLayout.hh) ·
[Transform layout](../../../src/engine/starlight/renderer/core/TransformParameters.hh) ·
[Vertex shader](../../../assets/shaders/textured.slangh)

Acceptance and recording keep every block supplied by the draw. They select
shared pass blocks and frame depth reads by the names in shader reflection.
Every declared frame color read is required for each draw in the pass.
Acceptance checks required names, uniqueness, and sizes using block layouts.
It checks the resources and geometry of each shared draw list once. It checks
shader parameter blocks separately for each pass that uses the list, since
passes can supply different parameters and texture bindings. Only draws
attached to a pass enter the plan.
Recording packs the resolved texture indices into blocks for each draw and
adds those handles to the draw's sampled resources.
[Draw parameter selection](../../../src/engine/starlight/renderer/frame/DrawParameters.cpp) ·
[Acceptance](../../../src/engine/starlight/renderer/frame/FramePlanValidator.cpp) ·
[Draw encoding](../../../src/engine/starlight/renderer/frame/DrawListEncoder.cpp)

## Sampled resources

Texture and sampler handle IDs select shader table entries. The CPU generation
distinguishes an old handle from a reused entry. A material captures published
handles and packs their indices into a named block. The request declares every
candidate the shader may access, including indirect choices. Metal builds a
per-draw argument table snapshot from the draw's sampled dependencies and marks
the referenced textures resident for shader reads.
Acceptance checks every declared sampler index against the shader's reflected
sampler arrays. For draws with explicit texture-kind requirements, a declared
sampler also requires a sampler array.
[Material](../../../src/engine/starlight/asset/Material.cpp) ·
[Sampled resource validation](../../../src/engine/starlight/renderer/frame/FramePlanValidator.cpp) ·
[Metal binding](../../../src/engine/starlight/platform/metal/MetalRenderPass.cpp) ·
[Metal handle lookup](../../../src/engine/starlight/platform/metal/MetalResourcePool.cpp)
