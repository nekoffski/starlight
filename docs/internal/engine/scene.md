# Scene

## Entities

A scene owns a registry of typed components. Entity handles hold scene identity
and a stable ID without keeping the scene alive. Removing an entity expires its
handle. Model instances and point lights use a transform component for placement.
An instance's model reference points to shared [model data](models.md).
[Scene](../../../src/engine/starlight/scene/Scene.hh) ·
[Entity handle](../../../src/engine/starlight/scene/ecs/Registry.hh)

## Edits

A transaction stages edits to one entity. Normal reads during the callback see
committed state. After the callback returns, the writer publishes staged changes
in order if validation passes. A failed edit or a reentrant mutation prevents
the staged changes from publishing.
[Registry](../../../src/engine/starlight/scene/ecs/Registry.cpp) ·
[Scene tests](../../../src/engine/tests/scene/Scene.test.cpp)

## Environment

The scene holds its background and diffuse irradiance separately from entity
components. Setting a skybox checks that its cubemap, sampler, program, and
fullscreen geometry are ready. Updating irradiance can change lighting while
the same background stays visible. See [request building](render-requests.md#scene-capture)
for how this state is captured.
[Scene environment](../../../src/engine/starlight/scene/Scene.cpp)
