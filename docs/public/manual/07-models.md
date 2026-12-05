# 7. Models

A model stores a hierarchy of nodes. Each node has a transform relative to
its parent and can point to a shared mesh. Place the same model in several
scenes or at several positions without duplicating its geometry.

## 7.1 Import a static model

Pass `loadModel()` a path under the configured asset directory or an absolute
path. It returns a `ModelRef` with published geometry. Choose the overload
by how you want the model to look.

| Input | Result |
| --- | --- |
| Published material | Applies that material to every part. The shader must accept the imported `Vertex3` layout. |
| Published metallic-roughness shader | Builds opaque materials from the model's base color, metallic, and roughness. |

```cpp
const auto marker = kc::unwrap(
    assets.loadModel("models/trail_marker/trail_marker.glb", shader));
```

GLB embeds its resources. JSON glTF can refer to local buffer and image files
relative to the document. The loader selects the default scene or the only
scene. It imports static triangle lists with positions, normals, and optional
UV0, and preserves mesh sharing between nodes.
[Model loading](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/AssetSystem.cpp) ·
[Trail marker export](https://github.com/nekoffski/starlight/blob/main/assets/models/trail_marker/export.py)

## 7.2 Export within the import limits

Use plain glTF 2.0 data for static models. Animation, skinning, morph targets,
sparse accessors, and extensions are outside this importer. Keep the document
and its sidecars within the 64 MiB combined read budget. Use relative sidecar
paths inside a trusted project directory.

For authored materials, use opaque, single-sided surfaces. Base-color images
can be PNG or JPEG and require UV0. The importer uploads them as sRGB and
limits decoded images to 128 MiB per import. It supports matching min/mag
filters at the base level and matching repeat or clamp-to-edge on both axes.
Use a material override when the asset's appearance uses features the stock
authored-material importer cannot represent.
[Import validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/GltfLoader.cpp) ·
[Sidecar reads](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/GltfFileReader.cpp)

## 7.3 Compose a model in code

Use `Model::create(nodes)` for a hierarchy built in code. Store parents before
their children. A node without a parent is a root. A node without a mesh groups
its children. The model stays immutable after construction. The scene supplies
each instance's world transform.
[Model interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Model.hh)
