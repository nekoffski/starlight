# Working on Starlight

Starlight is a C++23 game engine built with CMake and Conan 2. Start with
[README.md](README.md) for setup and [docs/README.md](docs/README.md) for knowledge nodes.

## Documentation follows code

- Do not create ADRs (Architecture Decision Records).
- Keep persistent project documentation and TODO lists in `/docs`. Store
  disposable plans in the ignored `/agent-out` directory. Update relevant
  knowledge nodes in the same change as the code they describe.
- Code is the source of truth. Architecture, design ideas, terminology, and
  interface documentation describe what exists in the repository. They evolve
  from implementation; they do not prescribe speculative implementation.
- Read the relevant code before updating a node. Link to supporting source files;
  do not invent behavior, APIs, guarantees, or rationale.
- Do not present proposals, TODOs, empty types, or backend stubs as implemented
  features. Keep future plans out of current-state knowledge nodes.
- Correct or remove stale claims when behavior changes. Update existing nodes
  instead of adding parallel design documents or decision histories.
- If something cannot be verified from the repository, leave it out and report
  the uncertainty. Do not change code just to match stale docs.

## Repository map

- `external/kcore/`: shared utilities, containers, filesystem, threading, queues,
  logging, and profiling. Both Starlight and Anchor consume kcore `main`.
- `src/engine/starlight/`: engine library. `core/` has foundational aliases,
  engine configuration and error codes; `runtime/` has the polling event loop,
  `event/` event dispatch, and `asset/` assets, loaders, and CPU material values.
- `src/engine/starlight/window/`: the window interface and physical input types.
  SDL supplies native keyboard/mouse state; window/input events live in `WindowEvents.hh`.
- `src/engine/starlight/camera/`: camera matrix interface, Euler perspective camera,
  and window-driven fly/orbit controllers. Rendering receives copied blocks.
- `src/engine/starlight/geometry/`: owned CPU geometry data, typed procedural
  builders, and vertex definitions. Assets and renderer uploads consume the same data.
- `src/engine/starlight/scene/`: CPU model instances and transforms, with
  material/model-aware render request assembly.
- `src/engine/starlight/renderer/`: `frontend/` handles request acceptance, draw
  recording, and graphs; `executor/` dispatches render-thread commands; `rhi/`
  defines device interfaces; `core/` contains resource descriptions and handles.
- `src/engine/starlight/platform/`: SDL windows and backend code. Metal has a
  device implementation; Vulkan device selection currently returns null.
- `src/sandbox/main.cpp`: engine rendering example. `src/editor/main.cpp` is
  currently a standalone SDL window/event loop.
- `src/engine/tests/`: GoogleTest tests, registered in its `CMakeLists.txt`.
- `assets/shaders/`: Slang sources; `bin/compile_shaders.sh` compiles them and
  writes adjacent reflection JSON.

## Build and checks

Run from the repository root:

```sh
git submodule update --init --remote external/kcore
make bootstrap       # Once per compiler setup; CXX can select the compiler
make build-debug     # Installs Conan dependencies, configures, builds
make build-release
make test            # Builds Debug, then runs CTest
make fmt-check       # Checks tracked C++ files using .clang-format
```

After a Debug build, `ctest --preset conan-debug --output-on-failure` reruns tests
without rebuilding. Use CTest's `-R` option to select tests by name.
`make clean` deletes `build`, `CMakeUserPresets.json`, and `.starlight`, including
its compiler profile; bootstrap again afterward.

## Change discipline

- Write commit subjects as `type: imperative summary`, using the established
  prefixes `feat:`, `fix:`, `refactor:`, `docs:`, and `test:` as applicable.
- Name public operations for what callers ask them to do and the domain
  object they receive. Follow the vocabulary and method patterns of the
  owning module. For path-based asset loading, use names such as
  `loadTexture(path)` and select the file format and decoding policy inside
  the asset layer. Keep format-specific names on the loaders that implement
  them.
- Check related names together at a real call site. Give inputs, outputs,
  and helpers names that reveal their distinct roles and relationships.
  Qualify generic nouns such as `Item` or `Data` when their role would
  otherwise be unclear. Reuse an existing term when it means the same thing.

- If the straightforward implementation would break an existing design
  contract or require a workaround that introduces a code smell, stop before
  changing the code. Explain the blocker, the contract or behavior at risk,
  and the viable design options. Agree on the approach before proceeding.
- After each implementation phase, stop for review and summarize where to start,
  which files to read next, and the key behaviors or tradeoffs to focus on.
- Do not use raw `new`; use `std::make_shared` or `std::make_unique`.
  For factory-controlled construction, use a private `Guard` type and a public
  explicit constructor accepting it so the factory can construct in place.
- Read affected code and callers first. Reuse existing helpers, keep changes
  focused, and preserve unrelated working-tree edits.
- Match surrounding C++ conventions: `.hh` headers, `.cpp` sources, namespace
  `sl`, and `.clang-format` (Google base, four-space indentation).
- Reuse kcore's current APIs instead of restoring duplicated utilities. Access
  paths and filesystem operations through kcore's abstractions. Access
  logging as `log::` through `core/Core.hh`. Generic errors use `kc::ErrorCode`;
  engine/backend errors use Starlight's own `std::error_category`. Preserve
  categories when propagating errors. Ask before moving new facilities to kcore.
- Use the [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)
  as the code-quality baseline. Use
  [GoF design patterns](https://www.informit.com/store/design-patterns-elements-of-reusable-object-oriented-9780201633610)
  to assess responsibilities and coupling; introduce a pattern only when it
  solves a concrete problem.
- Follow [F.16](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#Rf-in)
  and [F.18](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#Rf-consume)
  for parameter passing. Pass cheap inputs such as scalars, handles, and
  spans by value. Borrow larger read-only inputs and all read-only math
  vectors and matrices with `const T&`. Use `T&&` and `std::move` for ownership
  transfers. Pass by value when the function needs its own mutable copy.
- Consider an input struct with named fields when positional arguments make
  a function call hard to understand, especially for repeated booleans or
  integers or a long parameter list.
- Optimize for human review: use lowerCamelCase for constants and plain
  `constexpr` unless shared object identity requires `inline`. Name non-obvious
  limits, explain reserved indices, and give complex predicates meaningful names.
- Keep functions focused. Prefer standalone implementation helpers for separable
  work; keep method groups and adjacent type/command declarations separated by
  blank lines. Use named types for repeated or long container declarations.
- Use comments to explain non-obvious logic, invariants, or interface contracts.
  Let clear names and code structure describe the routine steps.
- Group statements by purpose within functions. Use one blank line between
  distinct steps such as validation, preparation, and drawing. Keep closely
  related statements together, such as a lookup and its immediate error check.
- If a function call in an `if` initializer spans multiple lines, evaluate it
  first into a variable, then check that variable in `if`. Use `r` for status-only
  results such as `Result<void>`; use descriptive names for results carrying values.
- Do not use output parameters. Return values directly, or use `Result<T>` for
  fallible operations; return updated state instead of mutating a caller's output
  argument. Keep required native API output parameters confined to the backend.
- Prefer explicit control flow when Result combinators obscure sequencing or
  side effects. Independent asset updates must continue after an error.
- Use `log::expect` for thread and invariant checks so they remain active in
  Debug and Release builds.
- Use existing `Result<T>`/`Error` patterns for fallible operations. Preserve
  resource cleanup and render-thread ownership when changing renderer code.
- Register new compiled sources and tests in the appropriate `CMakeLists.txt`.
  Add or update focused tests for behavioral changes.
- Run checks appropriate to the change. Report what passed, what was not run,
  and blockers; do not claim runtime or backend support without testing it.

## Window and input contracts

- Keep query methods on the window interface, native state in SDL,
  and concrete event payloads beside their owning module. Window/input events use
  `window/WindowEvents.hh`; the application-wide quit request remains in
  `event/Events.hh`. Keep generic event transport independent of window types.
  Native handlers translate events into typed notifications through the injected
  bus. Use SDL's keyboard/mouse queries with per-window focus checks; avoid
  duplicate button caches and frame-reset machinery. Keep SDL types in the backend.
- Poll once per engine-loop iteration through one SDL window; the implementation
  routes the shared queue to each native window's owner and injected bus. Queries
  work before event dispatch. Window access and lifetimes use the main thread.
  Balance SDL subsystem references independently for each window.
  Forward individual window close requests on their owning bus; callers decide
  when to destroy windows, independently of application-wide quit requests.
  Record close intent in callbacks and destroy windows after event dispatch
  returns, respecting the broker's existing subscription-locking contract.
- Use held-state queries for continuous input and typed events for key/button
  transitions, movement, and scrolling. Notifications retain the existing bus
  delivery semantics. See `docs/window-input.md` for query and routing details.

## Renderer evolution constraints

- Renderer code must not include or depend on `asset/` or `scene/`. CPU scene
  and asset ownership belongs above the renderer. Higher-level code produces
  renderer requests containing owned snapshot data and non-owning resource
  handles; renderer command ownership and safe GPU retirement remain renderer
  responsibilities.

- Vulkan is a target backend even while its implementation is absent. Evaluate
  renderer contracts against both Metal and Vulkan; keep native objects,
  binding locations, upload mechanics, and synchronization inside the backend.
- Define CPU message ownership, resource readiness, and GPU lifetime explicitly.
  Command acceptance, render-thread completion, and GPU completion are distinct.
- Required texture lifetime contract: releasing a texture from the caller must
  not invalidate accepted frames, including requests still pending on the CPU
  and work running on the GPU. The renderer handles safe retirement. This is
  implemented by draining accepted requests and waiting for GPU idle on release;
  preserve the guarantee if replacing that blocking path with deferred retirement.
- Prefer a mixed binding architecture using modern approaches such as bindless
  resources where feasible. Evaluate resource and shader-binding contracts on
  both Metal and Vulkan; do not force every resource through one binding model
  or describe bindless access as implemented until it exists in code.
- Agreed binding direction: renderer-managed indexed tables for sampled textures
  and reusable samplers, with explicitly bound parameter blocks for frame/draw
  data. See `docs/shader-pipeline.md` for the implemented contract and limits.
- Frame submissions must declare every texture/sampler they might access,
  including candidates selected indirectly by GPU data. Use those dependencies
  for retention and backend residency; future helpers can generate declarations.
- The user will review all code by hand. Keep the implementation and diff as
  small as possible: reuse the existing command path, add only the agreed
  capabilities, and avoid unrelated refactors or a general resource framework.
  Small scope must still preserve validation and correct resource lifetime.
- Renderer stages select depth policy; request views contain no depth switch.
  Keep attachment format/clear configuration separate from pipeline comparison
  and writes. Validate pipeline/pass depth compatibility before native binding.
- Matrix parameters use GLM `Mat4f` with explicit column-major shader compilation
  and `mul(matrix, vector)`. Preserve agreement between CPU and shader layouts;
  `ShaderParameterBlock::fromValue` copies bytes without packing or transposing.
- Camera pose uses radians and `viewToWorld = T * Ry * Rx * Rz`, with +Y up and
  zero rotation looking along -Z. Projection explicitly uses right-handed 0..1
  depth. Keep camera input policy separate from matrix calculation and RHI.
  RenderView owns per-view blocks; validate material/draw/view completeness for
  each view and reject overlapping block names. See `docs/camera.md`.
- AssetSystem centrally stores shader/texture/sampler/geometry records behind strong references.
  Asset operations and reference lifetimes are engine-thread confined; pump
  `update()` to publish renderer futures and clean up unused records. Keep the
  shared lifecycle machinery reusable and resource-specific operations small.
  ShaderAsset/TextureAsset implement operations through an injected renderer
  proxy; SamplerAsset queues immutable sampler creation. References forward to
  their resource objects, and AssetSystem coordinates storage and lifecycle.
  Keep sampler ownership independent of textures; materials pair their handles.
  Keep resource constructors/initializers private to their typed stores. Register
  ownership and allocate cache storage before submitting creation; preserve
  completed futures until retirement bookkeeping can succeed. Preserve symlink
  semantics in shader loading paths and cache keys.
  Use `waitForPending()` for blocking startup loading.
  GeometryRef retains one immutable uploaded primitive. Preserve upload byte/index
  validation and primitive retirement: drain accepted frames, wait for GPU idle,
  then release buffers and erase the primitive record. See `docs/geometry.md`.
  CPU meshes retain geometry/material references per part and are shared through
  MeshRef. CPU models share parent-first node arrays with local matrices and mesh
  references through ModelRef. Model draws compose node matrices into the engine's
  `transform` block. Scene owns model instances with scene-local stable IDs and
  world matrices. `RenderRequestBuilder::setScene()` captures one scene's models.
  Model/mesh
  draws retain owners through preparation; retain an
  owner through submission acceptance. CPU materials retain shader/texture/sampler
  references and are shared through MaterialRef. Request preparation rejects captured handles after successful
  asset replacement; rebuild bindings and packed indices. Release material and other asset references,
  finish asset shutdown, then stop rendering. Renderer messages remain independent
  of asset wrappers. See `docs/shader-pipeline.md` for the full contract.
- For the texture milestone, the goal is the existing triangle sampling a
  procedural checkerboard. Put procedural helpers in `asset/`; image-file
  loading is out of scope. Keep procedural generation independent of asset lifetime
  management.
- The first texture slice is immutable 2D RGBA8 with one mip level and initial
  pixel upload at creation, plus separate reusable samplers. Texture updates,
  mip generation, and additional texture types are outside this first slice.
- Discuss extension cases before fixing a public contract, but implement only
  the agreed scope. Record new contracts in `/docs` when implemented, with
  source references; keep unimplemented proposals in the discussion.
