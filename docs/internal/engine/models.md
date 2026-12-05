# Models

## Node hierarchy

A model is an immutable array of nodes. Each node stores a local transform, an
optional parent index, and an optional shared mesh. A grouping node has no mesh.
Every parent appears before its children, so traversal can reuse the parent's
computed transform. Multiple roots and repeated mesh references are valid.
[Model](../../../src/engine/starlight/asset/Model.cpp) ·
[Model tests](../../../src/engine/tests/asset/Model.test.cpp)

## Mesh parts

A mesh is a shared collection of parts. Each part pairs a published geometry
reference with a material and can select an index range. Mesh construction
checks that the geometry is published and a material is present. The renderer
checks the selected range against the uploaded primitive at frame acceptance.
[Mesh](../../../src/engine/starlight/asset/Mesh.cpp) ·
[Geometry ranges](geometry.md#index-ranges)

`Model::fromGeometry()` constructs a one-node model whose mesh covers the
entire primitive. The same representation holds hierarchy from
[glTF import](assets.md#model-import).
