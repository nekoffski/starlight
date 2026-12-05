# 4. Shader bindings

The renderer binds named parameter blocks and indexed sampled resources.
Reflection defines the names, types, sizes, and target-specific bindings the
shader expects.

## 4.1 Read target reflection

`compile_shaders.sh` produces a Metal library on macOS or SPIR-V on its
other supported shell targets. It writes reflection next to the compiled
file as `<compiled-file>.json`. The loader reads both files and builds a shader
description with entry points, vertex locations, uniform sizes, and resource
arrays. Metal buffer offsets and SPIR-V descriptor locations describe different
layouts.
[Shader compile script](https://github.com/nekoffski/starlight/blob/main/bin/compile_shaders.sh) ·
[Reflection parser](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/ShaderReflection.cpp)

The parser accepts numeric arrays in ordinary uniform data. It rejects a
block that mixes ordinary data with sampled resource arrays. A Metal shader
can declare separate arrays for 2D color, cube color, 2D depth, cube depth,
and samplers. The Slang `[SampledDepth]` annotation distinguishes depth arrays.
[Reflection tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/asset/ShaderReflection.test.cpp)

## 4.2 Match named blocks

`ShaderParameterBlock::fromValue()` copies the value's existing bytes.
Packing and padding come from the caller's data layout. The stock `view`
block holds `worldToView` and `viewToClip`. The `transform` block holds
`modelToWorld` and the normal transform, derived from the inverse transpose
of the model's linear part. Each block contains two column-major matrices
and occupies 128 bytes.

The encoder selects pass blocks whose names are reflected by the draw's
shader. Acceptance checks the combined draw and pass inputs before queueing.
Missing, duplicate, or wrong-sized required inputs are errors. Native binding
checks run when the pass records.
[Transform layout](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/core/TransformParameters.hh) ·
[Frame validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/Renderer.cpp)

## 4.3 Declare sampled resources

Texture and sampler handle IDs select shader table entries. The CPU handle's
generation distinguishes a live entry from one that has been reused. A material
packs indices into blocks and retains the backing references. A request
declares every possible sampled candidate, including those selected by GPU
data. Per-draw dependencies select which handles the encoder binds.

Metal builds a fresh argument table for the draw and marks declared textures
resident for shader reads. Resource arrays hold up to 64 entries. Inline
parameter and table buffers are limited to 4096 bytes. Vertex geometry uses
reserved buffer slot 30. Indexed texture and sampler creation requires Metal 3.
[Metal bindings](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalRenderPass.cpp) ·
[Metal resources](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/metal/MetalResourcePool.cpp)
