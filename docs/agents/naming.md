# Naming Starlight code

## Use the domain vocabulary

1. Describe what the caller needs in one sentence. Identify the concept, operation, or guarantee that distinguishes it from its neighbors. Search nearby declarations, callers, and tests for the established term. Use one term for one concept throughout.
2. Before naming a type, explain what one instance represents, or what responsibility the type fulfills. Identify the state it owns, the information it carries, or the work its public operations perform. Choose a name for that role.
3. Compare the candidate with a plausible alternative at a real call site. For a new API, sketch the intended call. Read the type, variable, and operation names together. A reader should be able to predict why the object is needed and what the call does. Drop words already clear from the receiver or namespace when the shorter name stays unambiguous.
4. If both names fit several unrelated jobs, check the [responsibility boundary](design-guidelines.md#patterns-and-antipatterns) before proposing a rename. A rename alone cannot separate those jobs.

## Types and files

- Prefer a familiar domain noun when it fully identifies the type. Examples include `Scene`, `Model`, `Camera`, and `ProjectAssets`. Add a role word when it distinguishes the type from another concept.
- Name collaborators for their concrete responsibility. For example, `SceneSerializer` saves and loads scenes, and `SceneResourceLoader` prepares scene resources. A name such as `ScenePersistence` leaves serialization, storage, and document lifecycle equally plausible.
- Distinguish the information a data type carries from the operation that consumes it. A name such as `AssetLoading` could refer to a loader, work in progress, or loading dependencies. A type that bundles an asset system, lookup callback, and shader paths for loading could be named `AssetLoadingContext`. A type that performs the loading could be named `AssetLoader`.
- Use role words for data types when they express a real distinction. A request expresses intent, a plan describes prepared work, a description specifies an object, settings hold configurable choices, a context supplies dependencies or information for a particular operation, and a view borrows existing data. `RenderRequest`, `FramePlan`, `ToneMappingSettings`, `RenderPath::PrepareContext`, and `ShaderInterfaceView` illustrate these distinctions.
- Question vague topic names and broad labels such as `Management`, `Handling`, `Processing`, `Persistence`, `Manager`, `Handler`, `Helper`, `Processor`, and `Context`. Ask what additional information a more specific name would give the caller. Keep conventional terms when they identify a well-defined role or technique, such as the stateless `ToneMapping` algorithm. Avoid naming a type after the implementation task or using a broad name to accommodate hypothetical future responsibilities.
- Avoid long strings of nouns and generic suffixes that only make a vague name sound more specific. For example, `RenderRequestBuilder` tells callers what `build()` produces, while `RenderRequestManager` leaves creation, queuing, and storage equally plausible.
- Name a file for the concept it owns. Match a type-centered file to its type, as in `Scene.hh` and `Scene.cpp`. Use `.hh` for headers, `.cpp` for implementations, and `.test.cpp` for GoogleTest sources.

## Spelling and values

| Kind | Convention | Examples |
| --- | --- | --- |
| Types | PascalCase | `Scene`, `RenderPassEncoder` |
| Functions, public fields, locals, constants, and enum values | lowerCamelCase | `addPointLight`, `entityToWorld`, `frameSlotRetryDelay`, `noPendingFrame` |
| Private data members | `m_` followed by lowerCamelCase | `m_registry`, `m_pendingFrames` |

Include units and coordinate spaces when they affect interpretation, as in `pitchRadians` and `entityToWorld`.

## Functions and methods

Choose a verb that makes caller-visible effects clear. For example, `attachSurface(provider)` communicates a lifecycle operation. A query name promises that the call leaves caller-visible state unchanged.

- Name a property getter after the property, without a `get` prefix. Examples include `pose()`, `projection()`, `drawableSize()`, and `viewMatrix()`. This applies to stored and derived properties.
- Use `set<Property>(value)` to assign a specific value, as in `setPose(pose)` and `setProjection(projection)`. A setter can validate its input and update dependent state. Use a verb that describes the operation when the caller requests a change relative to the current state or a lifecycle action, as in `orbit(delta)` or `clearSkybox()`.
- Name a read-only boolean query as an affirmative question. Use `is` for state or classification, `has` for presence, and `can` for capability. Use a domain verb or established vocabulary where it reads naturally, as in `castsShadows()`, `contains(id)`, and `empty()`. For a writable boolean state, pair names such as `isBloomEnabled()` and `setBloomEnabled(bool)` by keeping the same property words.
- Use a verb that explains how a lookup or read behaves. Prefer `find<Property>(key)` when a miss is an ordinary result. Preserve established generic access conventions such as the entity API's `find<T>()`, `read<T>()`, and `get<T>()`, which distinguish optional, checked, and required access. Name operations that return success after doing work for the work they perform, as in `submit(command)`.

## Factories and helpers

Use `Type::create()` or `Type::make()` for a factory that produces `Type`, including an owning reference or a `Result` wrapping it. For example, `Model::create(nodes)` creates a model.

Name a helper type for its responsibility. When it produces a different object, name the output in the operation and the receiving variable, as in `auto skyDraw = SkyboxDrawBuilder::makeDraw(*skybox, *camera, *shader);`.

## Tests

Use PascalCase for GoogleTest suite and case names. Use the existing suite for the type or feature. Name each case for the observable behavior, with the condition where it matters, as in `WorkspaceLayout.ResetsWhenSavedDockStateIsInvalid`.
