# 8. Scene

A scene owns entities and their components. It holds model instances, lights,
and environment values. Model data stays shared across instances.

## 8.1 Place and edit an entity

`addModel(model, modelToWorld)` creates an entity with a model and a transform.
Use `setTransform()` to move it. For custom components, use the entity's
`add()`, `set()`, and `remove()` operations. Adding requires an absent
component. Setting requires an existing one.

`read<T>()` returns an owned component value. `find<T>()` returns a borrowed
pointer or a null result for a missing component on a live entity. Use
`get<T>()` when you know the component exists. `entitiesWith<Ts...>()`
captures membership in creation order. Later reads see current values.
Access the scene on its owning engine thread.
[Scene interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/Scene.hh) ·
[Entity operations](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/ecs/Registry.hh)

Use `entity.transaction(callback)` to stage edits to one entity and publish
them together. Reads during the callback see the committed values. An invalid
operation, a reentrant mutation, or an exception discards the staged edits.
Destroying an entity invalidates its handles. The lantern demo checks this
before applying later controls.
[Lantern edits](https://github.com/nekoffski/starlight/blob/main/src/sandbox/demo/ModelImportDemo.cpp)

## 8.2 Place lights

`addDirectionalLight()` stores a direction toward the light and an intensity.
`addPointLight()` stores color, intensity, range, and shadow intent. Its
position comes from the entity's transform. A model and a point light on the
same entity move together. The stock forward path accepts one light of each
type.

## 8.3 Set the environment

`setSkybox()` takes a ready color cubemap, sampler, graphics shader, and
fullscreen triangle. `clearSkybox()` restores the clear background. Set
diffuse irradiance independently with `setDiffuseIrradiance()`. The material
demo's **I** key toggles that lighting contribution while leaving the skybox
visible.
[Skybox setup](https://github.com/nekoffski/starlight/blob/main/src/sandbox/demo/SkyboxAssets.cpp) ·
[Material demo](https://github.com/nekoffski/starlight/blob/main/src/sandbox/demo/MaterialDemo.cpp)

## 8.4 Skybox asset credit

The lantern and material demos use the 1K *Industrial Sunset (Pure Sky)*
panorama under CC0. Sergej Majboroda made the original. Jarod Guest edited
the sky-only version for Poly Haven.
[Original panorama](https://polyhaven.com/a/industrial_sunset_puresky) ·
[License](https://polyhaven.com/license) ·
[Bundled HDRI](https://github.com/nekoffski/starlight/blob/main/assets/skyboxes/industrial_sunset_puresky_1k.hdr)
