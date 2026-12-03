# Scene and ECS design

**Proposal for review.** Make `Scene` the engine-thread owner of entities and
typed components. Use the existing render request builder as the first system
that reads component combinations. The first demo is an imported lantern whose
mesh and point light move together and can be edited independently. The same
operations give a future editor an entity list and an inspector.

## Starting point in Starlight

`Scene` currently stores model instances, point lights, and directional lights
in separate lists. Models and point lights share a scene-local ID sequence.
Directional lights are shared immutable values. `addScene()` captures transforms
and point lights by value, retains immutable directional lights, and keeps strong
model references in the request builder. The builder or another owner keeps the
assets alive through submission acceptance. GPU retirement is already handled by
the renderer. [Scene](../src/engine/starlight/scene/Scene.cpp) ·
[Request builder](../src/engine/starlight/scene/RenderRequestBuilder.cpp) ·
[Resource lifetime](../docs/renderer-messaging.md) ·
[Snapshot integration test](../src/engine/tests/asset/AssetSystem.test.cpp)

## What the research suggests

| Source | Design evidence | Implication for Starlight |
| --- | --- | --- |
| [EnTT registry and storage](https://skypjack.github.io/entt/md_docs_2md_2entity.html) · [Conan recipe](https://conan.io/center/recipes/entt) | Header-only C++ registry with per-type sparse pools. Typed joins start at the smallest pool. Entity slots can be recycled with versions and default pool deletion can reorder entries. | Best library candidate for denser typed queries or broader C++ component extensibility. Preserve Starlight identity and ordering at the `Scene` interface. |
| [Flecs queries](https://www.flecs.dev/flecs/Queries.html) · [Relationships](https://www.flecs.dev/flecs/Relationships.html) · [Conan recipe](https://conan.io/center/recipes/flecs) | Archetype tables group matching compositions. Flecs can cache matching tables and query entity relationships. | Consider when graph queries or sustained iteration across many similar entities become concrete requirements. |
| [Bevy storage](https://docs.rs/bevy/latest/bevy/ecs/component/enum.StorageType.html) · [Unreal MassEntity](https://dev.epicgames.com/documentation/unreal-engine/overview-of-mass-entity-in-unreal-engine) · [Unreal Actors](https://dev.epicgames.com/documentation/unreal-engine/actors-in-unreal-engine) | Bevy offers storage choice per component. Unreal supports Actor composition and also groups Mass fragments into archetype chunks. Mass applies composition edits at a batch boundary. | An entity can feel like an object to its caller while the scene chooses storage and controls when edits become visible. |
| [Unity Entities baking](https://docs.unity.cn/Packages/com.unity.entities@1.4/manual/baking-phases.html) · [Transforms](https://docs.unity.cn/Packages/com.unity.entities@1.4/manual/transforms-concepts.html) · [Godot scenes](https://docs.godotengine.org/en/stable/getting_started/step_by_step/nodes_and_scenes.html) | Unity bakes authoring data for runtime and derives world transforms from authored transform data. Godot composes trees of nodes into reusable scenes. | Keep imported model structure, editable entity state, and render-derived values distinct. The first editor can edit live `Scene` components. |

Cox et al. compared two custom C++ ECS implementations in a Game of Life
workload. Their sparse-set implementation had lower initial instantiation
latency, and their archetype implementation had lower update latency at 10,000
and 50,000 entities.
The authors qualify the results by implementation and workload. Measure
extraction, multi-component iteration, and add/remove costs on a representative
Starlight scene. [Cox et al., CGVC 2025](https://diglib.eg.org/items/6e291ae6-e32c-4c21-a89b-021fd9986ede) ·
[Full paper](https://eprints.staffs.ac.uk/9315/1/cgvc20251224.pdf)

Aotani and Kamina formalize what reactive systems can observe when changes are
batched. Starlight can begin with a simpler rule. An edit takes effect when the
scene operation succeeds, and extraction observes the state at `addScene()`.
Specify notification and batch semantics when a caller actually needs them.
[Aotani and Kamina, OOPSLA 2026](https://dl.acm.org/doi/pdf/10.1145/3839467?download=true#page=1)

## Module layout

Keep the ECS implementation in an internal `scene/ecs/` module within the
existing `starlight` target. It owns live entity IDs, component storage, typed
queries, and atomic publication of staged changes. The registry creates and
returns generic `Entity` handles by value. `Scene` owns one registry and
supplies validation rules for engine component types.

The public scene interface remains `Scene`, `Entity`, and the callback-scoped
`EntityWriter`. Model references and light settings are scene component data.
`RenderRequestBuilder` reads them through the scene interface and assembles
the existing renderer payload. A separate library or Git submodule would
become worth evaluating if a second consumer needs the registry independently.

## Proposed entity interface

```cpp
auto lantern = kc::unwrap(scene.createEntity());
kc::unwrap(lantern.add<Name>("Lantern"));
kc::unwrap(lantern.add<Transform>(initialPose));
kc::unwrap(lantern.add<ModelComponent>(lanternModel));
kc::unwrap(lantern.add<PointLightComponent>(pointLightSettings));

kc::unwrap(lantern.transaction([&](EntityWriter& writer) {
    writer.set(Transform{movedPose});
    writer.remove<PointLightComponent>();
}));
```

- **Identity.** `Scene` owns the registry. A copyable `Entity` pairs a weak
  registry reference with a monotonically increasing local ID. Its operations
  check registry lifetime and entity liveness on the engine thread. Compare
  weak ownership identity and the local ID so equality also works after scene
  teardown. Reserve an invalid handle, report ID exhaustion, and keep `Scene`
  non-copyable and non-movable in the first slice. Saved scene identity will
  have its own format.
- **Composition.** `Scene::createEntity()` creates an empty entity.
  `entity.add<T>(...)` constructs and validates a component and reports an error
  if it already exists. `entity.set(value)` accepts a const reference and
  copies it into registry storage after validation. `entity.read<T>()` returns
  `Result<T>`, with `componentNotFound` for absent components and
  `invalidArgument` for invalid handles. `entity.remove<T>()` reports
  whether it removed a component. `entity.destroy()` releases all components
  and invalidates every copy of the handle.
- **Inspection and queries.** Enumeration and typed all-of queries return
  owned handle lists in creation order. A query on a const scene returns
  read-only handles. Mutable handles can be converted to read-only handles.
  `entitiesWith<Transform, ModelComponent>()` captures membership at the call
  site. `get<T>()` borrows a const reference when a component must be present.
  `find<T>()` borrows a const pointer, returning null for a missing component
  on a live entity and an error for an invalid handle. Use both borrows before
  a scene edit. `read<T>()` provides an owned copy.
- **Storage.** Use a live-ID set and lazily create one ordered pool per C++
  component type, indexed by `std::type_index` within each scene. A small
  type-erased interface lets destruction erase an entity from every pool.
  Games can attach their own unqualified, copyable C++ value types through the
  typed interface. Component value operations stay independent of scene mutation.
  Start by scanning live IDs for queries and use profiles of real scenes to
  decide whether to optimize joins or adopt denser storage. Editor metadata
  and dynamically described schemas can build on a separate interface.

### Synchronous transactions

`entity.transaction(callback)` provides a temporary `EntityWriter` scoped to
one entity. Its `add`, `set`, and `remove` operations use the same rules as
direct writes and act on staged state in call order. The writer retains its
first error and the transaction reports it after the callback. Callback reads
through entity handles see committed values. Finish validation and allocation
before publishing, then commit with operations that cannot fail. If an
exception escapes the callback, discard the staged edits and propagate it.

Keep the writer callback-scoped. Reject nested transactions and direct
mutations in the same scene while the callback runs, and abort the outer
transaction if either is attempted. If the scene is destroyed during the
callback, discard the staged edits. The transaction covers component changes
to one entity. A persisted draft or undo history can build on committed
changes when those editor workflows are designed.

### First components

| Component | Authoritative value and use |
| --- | --- |
| `Name` | Optional display string. Selection uses entity identity, so names can repeat and change. |
| `Transform` | Finite entity-to-world matrix, with identity as its default value. Model preparation continues to validate the affine transform and normal matrix. |
| `ModelComponent` | Strong `ModelRef`. Render extraction joins it with `Transform`. The model's existing parent-first node hierarchy stays inside the asset. |
| `PointLightComponent` | Color, intensity, range, and shadow intent. Render extraction joins it with `Transform` and uses the translation for position. Reuse point-light validation for the settings. |
| `DirectionalLightComponent` | World-space direction and intensity, with an immutable `DirectionalLightRef` backing the value. Validate edits and publish a new immutable value so earlier snapshots retain the prior one. |

An entity can carry both a model and a point light. A spatial component whose
transform is absent remains editable and enters extraction when the transform
is present. A directional light needs only its light component. Render query
order preserves the existing insertion order for the convenience creation paths.
[Model asset](../src/engine/starlight/asset/Model.hh) ·
[Point-light validation](../src/engine/starlight/renderer/lighting/PointLight.cpp) ·
[Directional-light preparation](../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp)

## Render extraction and editor path

`Application::draw()` continues to collect the scene through `addScene()` on the
engine thread. Extraction builds existing model draws and renderer light values
from typed queries. The builder retains model owners and captures mutable values
at collection. Renderer inputs continue to be draw data and non-owning resource
handles, point lights by value, and immutable directional-light references.
Editing a component or deleting an entity after collection affects the next
collection. The forward path owns light limits and shadow policy.
[Application draw](../src/engine/starlight/app/Application.cpp) ·
[Renderer scene payload](../src/engine/starlight/renderer/frontend/RenderScene.hh) ·
[Renderer TODOs](renderer-todos.md)

For the sandbox, keep one scene with a sun and a single point light. Create a
named lantern entity with a shared model, transform, and point-light component.
Move it, detach its light, then destroy it. The editor can later enumerate the
same entities, retain a selected handle, read current values, and submit
validated edits. Keep the first slice flat. Design scene parenting, saved
identity, and undo when those editor workflows become the next deliverables.

## Implementation plan

Every phase leaves a working build, focused tests, and current-state docs for
the behavior it ships. Target 300 added or rewritten production lines per
phase, with a ceiling of 400. Count C++ and production build changes, report
deletions separately, and list test and documentation changes separately.
Split an over-budget phase at a working boundary. If the behavior needs one
larger change to preserve a contract, explain why and get approval first.

### 1. Entity lifetime and model components

**Budget estimate.** 330–400 production lines.

Start review at `Scene.hh` and the entity interface. Add registry lifetime,
mutable and read-only handles, lazy typed pools, and ordered queries.
Implement `Name`, `Transform`, and `ModelComponent`. Move model ownership and
the model branch of `RenderRequestBuilder::addScene()` together. Keep the
model creation and transform helpers as adapters over the component storage.
Keep legacy light storage and extraction as the sole light path for this phase.
Use one local ID allocator for ECS entities and legacy point lights. Keep the
legacy light IDs out of typed queries until their migration in phase 2. Migrate
model accessor callers and tests to typed queries in this phase.

Review stale handles after destruction and scene teardown, distinct handles
across scenes, add versus replace, invalid edits, custom component lifetime and
replacement failure, query membership and order, and the existing model
snapshot and retirement tests. Update the CPU scene
section of [geometry](../docs/geometry.md) with the model path and the light
behavior present at this checkpoint.

### 2. Light components and render extraction

**Budget estimate.** 150–240 production lines.

Start review at the light components and `RenderRequestBuilder::addScene()`.
Move both light types onto the entity registry and switch their extraction in
the same phase. Use the entity transform as the point light's position source.
Keep directional light values immutable once captured. Migrate the light
callers and preserve the convenience helpers where they still serve a caller.
Make directional creation checked. Keep light limits and shadow selection in
the forward path. Move non-template registry definitions into `Registry.cpp`.

Verify a model and light share one transform, removal of either component is
independent, and earlier snapshots survive edits and deletion. Cover
directional replacement and the existing point-light position behavior. Update
[geometry](../docs/geometry.md) and [renderer messaging](../docs/renderer-messaging.md).

### 3. Synchronous entity transactions

**Budget estimate.** 140–240 production lines.

Start review at `Entity::transaction()` and its commit path. Add the scoped
writer over the direct component rules and stage only the component types it
touches. Verify that a move and light removal publish together, an invalid
later edit rolls back earlier staged changes,
callback exceptions discard the edit, and reentrant writes abort the outer
edit. Check same-type edits follow call order, teardown discards staged edits,
and render collection observes committed values. Document the implemented
behavior in the scene knowledge.

### 4. Sandbox verification

**Budget estimate.** 60–130 production lines.

Start review at the sandbox demo. Use an existing imported model to demonstrate
the lantern entity. Show the model and light moving from one transform. Provide
a way to detach the light inside a transaction, then delete the entity and
exercise stale selection handling. Compile the sandbox shaders and verify the
workflow and existing demos on Metal. Document the controls in [README](../README.md).

### Handoff and commit gate

For each phase, run the focused CTest cases, the Debug build and suite, and
formatting checks on all changed C++ files. Use `make fmt-check` and explicitly
check new files while they are untracked. Report any skipped or blocked tests
with the reason. Keep the same scope through the maintainer review and resolve
or disclose its findings.

Then stop and hand off the uncommitted diff for manual review. Include the
production line count, files in reading order, changes in behavior, and check
results. The user's approval authorizes committing that phase and starting the
next after the commit, unless the user limits the approval. Keep unrelated
working-tree changes outside each commit.
