# 10. Materials and shader bindings

The renderer binds named parameter blocks and indexed sampled resources.
Reflection defines the names, types, sizes, and target-specific bindings the
shader expects.

## 10.1 Read target reflection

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

## 10.2 Match named blocks

`ShaderParameterBlock::fromValue()` copies the value's existing bytes.
Packing and padding come from the caller's data layout. The stock `view`
block holds `worldToView` and `viewToClip`. The `transform` block holds
`modelToWorld` and the normal transform, derived from the inverse transpose
of the model's linear part. Each block contains two column-major matrices
and occupies 128 bytes.

`DrawParameters` selects pass blocks whose names are reflected by the
draw's shader. Acceptance checks each shared list's geometry and resources
once, then checks the combined inputs for every pass that uses it.
Missing, duplicate, or wrong-sized required inputs are errors. Recording
uses the same selection policy and packs resolved texture indices into
the selected blocks.
[Transform layout](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/core/TransformParameters.hh) ·
[Frame validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/FramePlanValidator.cpp)

<section class="page-start">

## 10.3 Carry a material binding into a draw

A material retains its shader and the backing references for the textures and
samplers it uses. It supplies shared parameters such as surface factors. A
model draw supplies its transform and a view supplies its matrices. The shader
consumes the combination of draw and pass blocks selected by reflection.

<figure>
  <img src="../figures/shader-dataflow.svg" alt="Binding dataflow. A published texture and sampler provide indices for a material parameter block and full handles for the draw's resource declarations. Metal binds the block bytes and uses the handles to populate argument-table slots. The shader reads the indices from the block and the corresponding native resources from the table.">
  <figcaption><strong>Figure 10.1</strong> The material carries both slot indices and resource declarations. The parameter block selects a slot in the shader. The resource declaration supplies the object that Metal binds there.</figcaption>
</figure>

`MaterialBuilder::withBaseColorTexture()` records a texture and sampler for
the `draw` block. `build()` requires a 2D texture and published handles.
Successful texture replacement can change the captured handle, and shader
reload can change the captured shader version. Request preparation rejects
stale material bindings. Rebuilding the material captures the current values.

[Material builder](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/MaterialBuilder.hh) ·
[Material validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Material.cpp)

## 10.4 Declare sampled resources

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

</section>
