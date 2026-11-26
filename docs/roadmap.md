# Implementation status

This node records current code, rather than future plans. For the documentation
policy (including no ADRs), see [Maintaining knowledge nodes](README.md#maintaining-knowledge-nodes).

- **Renderer thread:** [RenderingSystem](../src/engine/starlight/renderer/RenderingSystem.cpp)
  starts a [RenderExecutor](../src/engine/starlight/renderer/executor/RenderExecutor.cpp).
  [RendererProxy](../src/engine/starlight/renderer/RendererProxy.cpp) submits commands
  to it.
- **Slang shaders:** [compile_shaders.sh](../bin/compile_shaders.sh) invokes
  `slangc` and emits compiled shaders plus reflection JSON.
  [ShaderLoader](../src/engine/starlight/asset/loaders/ShaderLoader.cpp) reads the
  compiled bytes and metadata.
- **Metal:** [MetalDevice](../src/engine/starlight/platform/metal/MetalDevice.cpp)
  implements the render device selected by
  [Platform](../src/engine/starlight/platform/Platform.cpp) for Metal builds.
- **Sampled textures:** [RendererProxy](../src/engine/starlight/renderer/RendererProxy.cpp)
  creates immutable RGBA8 textures and separate samplers. Metal uses indexed
  resource tables plus explicit parameter blocks; the sandbox uploads a procedural
  checkerboard. See [Shader pipeline](shader-pipeline.md) for limits.
- **Asset lifecycle:** [AssetSystem](../src/engine/starlight/asset/AssetSystem.cpp)
  stores shader/texture/sampler/geometry records behind strong references. Engine-thread updates
  publish asynchronous renderer creation/replacement and release unused resources.
  Shader paths share live records; texture replacement supplies complete pixels.
  See [asset ownership](shader-pipeline.md#engine-thread-asset-ownership).
- **Geometry assets:** [GeometryRef](../src/engine/starlight/asset/Geometry.hh)
  retains immutable uploaded triangles. Uploads validate bytes/indices; release
  drains accepted frames and waits for GPU idle. See [Geometry assets](geometry.md).
- **Transforms:** [Shader parameter blocks](../src/engine/starlight/renderer/core/ShaderDataLayout.hh)
  copy typed values into owned bytes. [Euler cameras](camera.md) calculate view
  and projection matrices supplied per view; the sandbox updates a model matrix
  per item/frame. [textured.slangh](../assets/shaders/textured.slangh) combines them.
- **CPU materials:** [Material](../src/engine/starlight/asset/Material.cpp)
  retains asset references and shares reusable blocks through `MaterialRef`. Frontend
  [request building](../src/engine/starlight/scene/RenderRequestBuilder.cpp)
  collects owned draw/view descriptions and composes material/draw/view blocks and declared
  dependencies at build time, before queueing.
  Renderer acceptance validates blocks against its shader description. The
  sandbox shows two checkerboard materials on cubes that share one geometry
  upload. GPU handles remain non-owning.
- **Depth:** the renderer's opaque pass selects clear-to-1, less comparison and
  depth writes. RHI attachment configuration is separate from pipeline draw state;
  binding validates compatibility. Metal caches depth attachments per surface and
  recreates them on resize. Depth-only passes can store D32 textures for later sampling.
  See [Depth state](renderer-design.md#depth-attachments-and-draw-state).
- **Vulkan:** source files exist in
  [platform/vulkan](../src/engine/starlight/platform/vulkan/), but
  `Platform::createRenderDevice()` returns null in the Vulkan branch.

See [Renderer design](renderer-design.md) for the implemented frame path.
