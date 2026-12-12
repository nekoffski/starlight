# 4. Geometry and primitives

`GeometryData` owns vertex and index bytes together with their layout. The
CPU format is shared by procedural builders, importers, and the upload path.
A geometry asset keeps an uploaded primitive alive.

## 4.1 CPU representation and upload

A layout describes one vertex stream using a stride, attribute locations,
formats, and byte offsets. `Vertex3` supplies position, normal, and UV.
Procedural builders produce this layout. A cube has flat face normals and
six consecutive indices per face. A sphere uses smooth normals and duplicates
vertices at its UV seam.

| Check before allocation | Constraint |
| --- | --- |
| Vertex layout | One stream of two-, three-, or four-component float vectors. Unique locations in 0–15. Four-byte alignment for stride and offsets; stride at most 2048 bytes. |
| Vertex bytes | Complete vertices at the declared stride. Each attribute fits within the stride. |
| Index bytes | Packed `u32` indices, complete triangles, and every index within the vertex count. |

The render thread allocates index and vertex buffers after validation. The
primitive record stores both handles, its layout, and its index count.
The asset layer publishes the resulting primitive handle through `GeometryRef`.

[CPU data](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/geometry/GeometryData.hh) ·
[Procedural builders](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/geometry/ProceduralGeometry.cpp) ·
[Layout validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/core/ShaderDataLayout.cpp) ·
[Upload](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/primitives/PrimitivePool.cpp)

## 4.2 Draw a range without copying buffers

Mesh parts can select index ranges on one primitive. `IndexRange{6, 6}`
selects the second face of the procedural cube, still using the original
vertex stream. Omit the range to draw the entire primitive. Explicit ranges
start on a triangle boundary, count complete triangles, and fit in the
uploaded index count. The renderer checks the range and the shader's
reflected vertex attributes before accepting the frame. Metal converts
the first index to a byte offset when it records the draw.

[Mesh part](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Mesh.hh) ·
[Renderer validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/FramePlanValidator.cpp) ·
[Metal geometry tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/MetalGeometry.test.cpp)
