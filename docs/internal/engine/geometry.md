# Geometry

## Upload

`GeometryData` owns vertex and index bytes plus the vertex layout. Procedural
builders produce the same CPU format consumed by the asset system and renderer.
Upload validates layout, byte counts, complete triangles, and index bounds
before allocating device buffers. The resulting primitive holds its layout,
buffer handles, and index count.
[Geometry data](../../../src/engine/starlight/geometry/GeometryData.hh) ·
[Procedural geometry](../../../src/engine/starlight/geometry/ProceduralGeometry.cpp) ·
[Primitive upload](../../../src/engine/starlight/renderer/frontend/RendererResourcePool.cpp)

## Index ranges

A primitive can serve multiple draw selections without duplicating buffers.
Omitting the range selects the whole primitive. An explicit range counts
indices, starts on a triangle boundary, and must fit the uploaded index data.
The renderer checks that the primitive layout supplies the shader's reflected
inputs before queueing. Metal translates the first index into a byte offset
when recording.
[Primitive validation](../../../src/engine/starlight/renderer/frontend/Renderer.cpp) ·
[Metal index drawing](../../../src/engine/starlight/platform/metal/MetalRenderPass.cpp) ·
[Geometry tests](../../../src/engine/tests/renderer/MetalGeometry.test.cpp)
