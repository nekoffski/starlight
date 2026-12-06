# 6. Models and static import

A model is an immutable node hierarchy. Nodes describe local transforms
and can share meshes. A mesh contains parts that pair uploaded geometry
with a material. Scene placement is stored separately from this model data.

## 6.1 Shared objects and independent placement

<figure>
  <img src="../figures/model-objects.svg" alt="UML object diagram. Two entities have different transform components and each holds a reference to the same Model. The model contains a root node and a child node; both can point to the same Mesh. One mesh part refers to Geometry and Material.">
  <figcaption><strong>Figure 6.1</strong> Two scene entities share one model. Moving either entity changes its transform. Node transforms, mesh parts, and geometry remain shared.</figcaption>
</figure>

`Model::create()` checks a parent-first node array. A node without a parent
is a root. A node without a mesh groups its descendants. Existing geometry
can also be wrapped in a single-node model with `Model::fromGeometry()`.
At request capture the scene provides the instance transform, which becomes
the starting matrix for each root.

[Model implementation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Model.cpp) ·
[Mesh implementation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Mesh.cpp) ·
[Shared instance tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/scene/Scene.test.cpp)

<section class="page-start">

## 6.2 From glTF to model references

`AssetSystem::loadModel()` first checks the supplied material or shader.
The glTF loader decodes the chosen scene into nodes, vertex and index data,
and material slots. The asset system queues geometry uploads and publishes
assets before composing the final meshes and node array. Nodes pointing
to one imported mesh share the resulting `MeshRef`. Failed imports leave
partially created resources to normal asset cleanup.

| Material source | How the import uses it |
| --- | --- |
| Published `MaterialRef` | Every part uses the supplied material. Frame acceptance checks the shader’s vertex inputs against the imported layout. |
| Published metallic-roughness `ShaderRef` | Material slots become opaque materials with authored factors and optional base-color textures. Shared images and equivalent samplers are reused within the import. |

[Import and publication](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/AssetSystem.cpp) ·
[glTF loader](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/GltfLoader.cpp)

## 6.3 Import boundary

The importer selects the default glTF scene or the only scene. It reads
static triangle lists with positions, normals, and optional UV0. GLB can
embed resources. JSON glTF can refer to local sidecars. Animation, skinning,
morph targets, sparse accessors, and extensions are outside the importer.

Source files share a 64 MiB read budget. Decoded geometry and decoded images
have separate 128 MiB budgets. Authored base-color images accept PNG or JPEG
and require UV0. Color uploads use sRGB. Authored surfaces are opaque and
single-sided, and support base-color texture as their only map. Their
samplers use matching min/mag base-level filters and matching repeat or
clamp-to-edge on both axes.

[Sidecar reads](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/GltfFileReader.cpp) ·
[Import tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/asset/AssetSystem.test.cpp)

</section>
