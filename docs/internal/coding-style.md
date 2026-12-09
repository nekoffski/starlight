# Starlight C++ style

Review the changed code from a real call site first. This guide applies the
[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)
to Starlight's conventions. Its emphasis on naming and code that needs human
judgment draws on [LLVM's coding standards](https://llvm.org/docs/CodingStandards.html#name-types-functions-variables-and-enumerators-properly)
and [Godot's C++ guide](https://contributing.godotengine.org/en/latest/development/engine/cpp_usage_guidelines.html).

## Name the operation and its result

- Name functions for what the caller asks them to do. Name types and values for
  their roles in the owning module. Read the names of related inputs, outputs,
  and helpers together. Qualify generic nouns such as `Item` or `Data` when their
  role is unclear. Reuse the module's term when it means the same thing.
  [Google C++ naming guidance](https://google.github.io/styleguide/cppguide.html#General_Naming_Rules)
- Name transforms by direction. `localToParent`, `modelToWorld`, and
  `worldToView` make composition and order reviewable at the call site.
  [Model draw preparation](../../src/engine/starlight/scene/RenderRequestBuilder.cpp) ·
  [Camera matrices](../../src/engine/starlight/math/CameraMatrices.hh)
- Put implementation detail in the layer that owns it. A caller asks for
  `loadTexture(path)`. The asset layer selects the format, and the loader owns
  the decoding policy. `createTexture(data)` names the separate operation of
  creating a texture from supplied data. See [AssetSystem](../../src/engine/starlight/asset/AssetSystem.hh).

## Reduce coupling across the whole path

- **Trace a real caller through execution.** Compare how the caller, validator,
  and implementation share the work before and after the change. Identify
  which decisions callers can stop making and which invariants have a single
  owner. If the same checks and translations move behind a new type or helper,
  explain which dependency that move removes.
  [C++ Core Guidelines P.11](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#Rp-messy)
- **Keep one authoritative representation per decision.** Reuse a type when
  the data and its rules mean the same thing. When two representations have
  different identities or lifetimes, convert where responsibility passes
  between modules. For example, the frame plan names a texture by frame ID,
  and recording resolves that ID to the device handle used by the backend.
  [Parnas on information hiding](https://doi.org/10.1145/361598.361623) ·
  [Render graph](engine/render-graph.md)
- **Give compatibility a concrete reason.** Identify the supported caller or
  documented guarantee that needs the old path. When a test uses a path that
  production callers never take, identify the behavior worth keeping and
  exercise it through the supported interface. Review any contract removal
  through the [phase workflow](workflow.md#deliver-and-review-one-phase).

## Make the call site and valid states clear

- Use a named input struct or a domain type when positional booleans, integers,
  or a long argument list hide intent. Choose fields the caller can name and
  understand, as in [DrawOptions](../../src/engine/starlight/app/Application.hh).
  See [I.4](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#ri-typed)
  and [I.23](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#ri-nargs)
  for interface guidance and [Abseil Tip 94](https://abseil.io/tips/94) for a
  worked example of adjacent booleans.
- Use `Opt<T>` for one value whose absence has a meaning, such as
  [a model node's parent](../../src/engine/starlight/asset/Model.hh). If several
  values must appear together, group them under one optional named struct, as
  [Application's WindowBinding](../../src/engine/starlight/app/Application.hh)
  does for a window and its target. Use an enum for named outcomes. When using
  a variant, write down the question it answers at the call site and name the
  alternatives as answers to that question. Keep fields used in only one
  state with that state. Share fields when they have the same meaning and
  rules in every alternative.
  [BloomMode](../../src/engine/starlight/renderer/postprocess/Bloom.hh)
  keeps filter settings in the enabled alternative. Validate remaining
  relationships at the boundary. See [C.1](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rc-org).
- Return values directly and use `Result<T>` for fallible operations. Keep
  failure, valid absence, and normal outcomes distinct. For example,
  `Result<DrawOutcome>` carries queue pressure as an outcome and retains an
  error for failed submissions. Return a named struct for related outputs.
  Keep required native API output parameters inside the backend.
  See [F.20](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rf-out)
  and [F.21](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rf-out-multi).

## Make ownership and failure visible

- Pass cheap inputs such as handles, scalars, and spans by value. Borrow larger
  read-only inputs and all read-only math vectors and matrices by `const T&`.
  Take `T&&` and use `std::move` when consuming an argument. Take a value when
  the function needs its own mutable copy.
  See [F.16](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rf-in)
  and [F.18](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rf-consume).
- Use `std::make_unique` or `std::make_shared` for allocation. For a factory
  that controls construction, pass a private `FactoryGuard` alias to a public
  explicit constructor, as in [Model](../../src/engine/starlight/asset/Model.hh).
  See [R.11](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rr-newdelete).
- Use kcore's paths and filesystem operations and `log::` through
  [Core.hh](../../src/engine/starlight/core/Core.hh). Use `log::expect` for
  thread and invariant checks in Debug and Release. Use `kc::ErrorCode` for
  generic errors and Starlight's category for engine/backend errors. Preserve
  error categories when propagating failures. Ask before adding to kcore.
- Use explicit control flow when result chaining hides order, cleanup, or side
  effects. Continue independent asset updates after an error.

## Keep the implementation readable

- Use `.hh` headers, `.cpp` sources, namespace `sl`, and the repository's
  [clang-format configuration](../../.clang-format). Use lowerCamelCase and
  plain `constexpr` for constants unless shared object identity calls for
  `inline`. Name limits and complex predicates. Explain reserved indices.
- Use a focused implementation helper for a separable operation and a named
  type for a long or repeated container declaration. Keep related statements
  together and use a blank line between steps such as validation and recording.
  Move a multiline call out of an `if` initializer and check its result
  immediately. Use `r` for status-only results and a descriptive name for values.
  See [F.2](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rf-logical).
- Consider established design patterns when evaluating responsibilities and
  coupling. Add a pattern when it solves a concrete problem in the change.
  [GoF patterns](https://www.informit.com/store/design-patterns-elements-of-reusable-object-oriented-9780201633610)

## Document contracts and non-obvious decisions

Read the declaration and a real caller first. Add a comment when it gives the
reader a fact they need to use or change the code correctly.

- **At a type definition**, explain its role, the source of a value, or an
  invariant shared by its uses. For example, `FrameDepthRead` links a texture
  declared by an earlier pass to the shader parameter that samples it.
  [Frame pass declarations](../../src/engine/starlight/renderer/frontend/graph/FramePass.hh)
- **At a method declaration**, give the caller the contract they need.
  Document meaningful absence, lifetime, ordering, side effects, and errors
  when the signature leaves them unclear. The recorder's skip behavior
  belongs on `FramePassRecorder::record()`, where a caller needs to know
  whether success publishes an output.
  [Frame pass recorder](../../src/engine/starlight/renderer/frontend/graph/FramePassRecorder.hh)
- **Beside an implementation**, explain why a step, order, or invariant
  matters. For example, the texture tracker sizes its write table once so
  references to entries stay valid through pass recording.
  [Texture tracking](../../src/engine/starlight/renderer/frontend/graph/FrameTextures.cpp)

Use the shortest explanation that preserves the necessary context. Leave
self-explanatory declarations, including enums with clear alternatives,
uncommented. When a rule moves in a refactor, move or remove its comment too.
