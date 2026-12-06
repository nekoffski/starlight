# 7. Scene state

A scene owns engine-thread entities and typed components. It supplies
instance transforms, lights, and environment values for rendering.

## 7.1 Identity and membership

An entity handle pairs a scene-local ID with a weak registry reference.
Destroying the entity or the scene invalidates the handle. IDs of surviving
entities stay stable.

`entitiesWith<Ts...>()` captures membership in creation order. Later reads
see current values. `read<T>()` copies a component. `find<T>()` borrows it
or reports absence. Adding requires an absent component. Replacing or
removing requires an existing one.

[Scene interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/Scene.hh) ·
[Registry and entity handles](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/ecs/Registry.hh)

## 7.2 Commit an edit to one entity

<figure>
  <img src="../figures/entity-transaction.svg" alt="UML activity diagram. A valid entity transaction stages edits in its callback while reads see committed components. The writer publishes staged operations in order if the callback returns, the scene stays open, and no edit or reentrant write failed. Errors and exceptions leave the staged operations unpublished.">
  <figcaption><strong>Figure 7.1</strong> One entity transaction. Reads through the entity see committed state during the callback. A failed edit, reentrant write, closed scene, or exception prevents publication.</figcaption>
</figure>

[Transaction commit](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/ecs/Registry.cpp) ·
[Transaction tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/scene/Scene.test.cpp)

## 7.3 Capture scene state for rendering

A model and point light on the same entity share its transform. Directional
light values are shared immutably in requests. Skybox and diffuse irradiance
are separate values on the scene.

`RenderRequestBuilder::setScene()` copies instance transforms and point-light
positions and captures the models, background, and irradiance. At build
time it resolves published skybox handles and converts model parts and
explicit draws into render items. A later scene edit affects the next capture.

[Scene edits](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/Scene.cpp) ·
[Scene capture](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/scene/RenderRequestBuilder.cpp)
