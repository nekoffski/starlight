# 6. Geometry

`GeometryData` owns vertex and index bytes on the CPU. Uploading it creates
a primitive with device buffers. A `GeometryRef` keeps that primitive alive.

## 6.1 Upload a procedural shape

`ProceduralGeometry::cube()` makes a unit cube centered at the origin with
flat face normals. Each face occupies six consecutive indices. The sphere
helper makes a unit-radius sphere with smooth normals and a UV seam.

```cpp
const auto cube = sl::ProceduralGeometry::cube();
const auto geometry = kc::unwrap(assets.createGeometry(cube));
kc::unwrap(assets.waitForPending());
const auto model = kc::unwrap(
    sl::Model::fromGeometry(geometry, material, "Cube"));
```

`fromGeometry()` makes a one-node model covering the whole primitive. Several
models can share one geometry upload. The shadow demo reuses a cube as a
spinning object and as a scaled floor.
[Procedural shapes](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/geometry/ProceduralGeometry.cpp) ·
[Shadow demo](https://github.com/nekoffski/starlight/blob/main/src/sandbox/demo/ShadowDemo.cpp)

## 6.2 Select a section

A mesh part pairs published geometry with a material. Leave its `indexRange`
empty to draw the whole primitive. Use `IndexRange{6, 6}` to select the second
face of the procedural cube. Both numbers count index elements and must align
to triangles. An explicit range must have a positive count and fit the uploaded
index data. It still addresses the original vertex data.
[Mesh parts](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Mesh.hh)

## 6.3 Supply custom vertex data

Describe the physical layout with a stride, attribute locations and byte
offsets. The upload path accepts one stream of float vectors with two, three,
or four components. Locations must be unique in 0–15. Stride and offsets
must be four-byte aligned, with a stride of at most 2048 bytes. Supply packed
`u32` triangle indices and vertex bytes that match the declared stride.

`Vertex3` supplies position, normal, and UV attributes. A shader can use a
subset of those locations. It must receive the reflected type at each location
it uses.
[Layout validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/core/ShaderDataLayout.cpp) ·
[Upload validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/RendererResourcePool.cpp)
