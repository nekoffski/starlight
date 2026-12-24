# Starlight C++ style

Use C++23 and follow the conventions of the subsystem you are editing. Match an existing API's types and ownership model when extending it. Follow the [naming guide](naming.md) for identifiers and files.

## Formatting and files

- Use the repository's [`.clang-format`](../../.clang-format) and format the files you change. Keep braces on control-flow bodies. Use `clang-format --dry-run --Werror <file>` to check a focused scope, or `make fmt-check` to check existing tracked and non-ignored untracked C++ and Objective-C++ files.
- Separate distinct steps within a function with a single blank line. Keep statements that serve the same purpose together. In a widget constructor, group each control's setup together and separate the layout, control groups, signal connections and initial refresh. Check these boundaries after formatting because clang-format cannot infer them.
- Register new compiled sources in the owning CMake target.
- Use `#pragma once`. Put the matching header first in its `.cpp`, then follow the file's include grouping. Give headers their own dependencies and forward-declare a type when a declaration only needs an incomplete type. Include dependencies used directly by the implementation in the `.cpp`. For example, a function that creates a `QMap` should include `<QMap>` even if a widget header happens to expose it.
- Keep engine code in `sl`, demo code in `sl::sandbox`, and editor code in `sl::editor`. Use an unnamed namespace for file-local constants and free helpers with no natural owning type.

## Filesystem access

- Use [`kc::Path` and `kc::FileSystem`](../../external/kcore/include/kcore/io/FileSystem.hh) for paths and filesystem operations in production code and tests. Convert framework strings at the boundary. Keep raw filesystem APIs, including `std::filesystem` and file streams, out of Starlight code.
- Check wrapper results and preserve the operation's guarantees. For example, use `kc::FileMode::createNew` when a write must fail if the file exists. If a capability is missing, address it through kcore.

## Expressions and control flow

- Use `not` for logical negation. Keep `!=` for inequality.
- Extract long `if` conditions into named `const bool` values that explain the decision. Keep simple checks inline. Preserve short-circuit evaluation when later checks depend on earlier ones.
- Avoid magic constants. Derive counts and sizes from their source when possible. Otherwise, define a named constant beside the contract it describes and reuse it across callers and tests.

## Function structure

- Keep functions and methods small and focused on one observable purpose. Keep steps that protect the same invariant together.
- Keep orchestration at a consistent level of abstraction. Extract cohesive steps into meaningfully named helpers when their inputs, results, and effects can be expressed clearly. Follow the [static helper rules](#static-helpers-and-factories) when choosing where they belong.
- Prefer early returns for validation and failure paths when they simplify the main path and reduce nesting.
- Review function bodies exceeding 50 lines of code (excluding blank lines and comments) for opportunities to decompose them. Keep a longer cohesive algorithm or operation together when extraction would obscure its control flow, state changes, or invariants.

## Comments

- Comment complex algorithms and non-obvious blocks where they are implemented. Explain the approach, the assumption it relies on, or why a particular order or calculation matters. In the HDR panorama loader, the comment on subtracting the sampled basis mean explains how it preserves uniform light on a coarse grid.
- Add a short comment at a class or method declaration when its purpose or behavior needs context. Explain the guarantee a caller needs, such as how long a borrow lasts, which thread owns the object, or when deferred work completes.
- Keep comments focused on the reason, constraint, or guarantee that a reader needs. Update them when the relevant behavior changes.

## Types and interfaces

- Use the types the API already speaks. Engine interfaces use types such as `u32`, `f32`, `Opt<T>`, and `Vec3f` where their width or meaning matters. Preserve the types expected by standard-library and platform APIs at their boundaries.
- Use Starlight's math type aliases from [`Math.hh`](../../src/engine/starlight/math/Math.hh) for concrete vector, matrix, and quaternion types. Add a matching alias when a required dimension or scalar type is missing. Spell underlying library types directly where needed to define aliases or generic math templates.
- Use input structs for functions and methods with complex parameter lists, especially when several related values, repeated types, or options make positional arguments difficult to understand. Group inputs by their domain meaning and use designated initializers at call sites to make each value's purpose explicit. Keep required inputs and their ownership and lifetime guarantees clear.
- Give plain data descriptions meaningful member defaults and use designated initializers where field names clarify a call. `ColorAttachment` and `PointLight` are examples. Use a checked factory when callers need a validated object. `Model::create` checks nodes before constructing a model.
- Use `enum class` for named modes and `std::variant` for alternatives with different payloads. `GltfMaterialMode` names import modes, and `SceneBackground` represents distinct background types.
- Before choosing `Opt<T>`, ask what an empty value means. Use it for genuine absence, such as a pass with no depth attachment. If empty means “use another mode,” name that alternative explicitly. Keep mode-specific data in the corresponding variant alternative so callers cannot combine incompatible fields. For example, `DepthDestination` distinguishes `ScalarDepth` from `DepthArrayElement`. Only the latter carries an index and count.
- Make mutability visible with `const`. Use a value when a call takes ownership of an object it can move into place, a `const` reference for a read-only object borrow, and `std::span<const T>` for a read-only contiguous range. Use `auto` where the initializer makes the type clear or its spelling adds no useful information.
- Constrain templates where callers need to satisfy a specific interface. `GeometryVertex` checks that the vertex type is trivially copyable and provides the layout required by `GeometryDataBuilder`.

## Static helpers and factories

- Put a stateless operation on the type that owns its contract. Use a private `static` member when it is an implementation detail of that type.
- Group related stateless operations declared in a header as public static members of their owning type. When there is no existing owner, use a focused type derived from `kc::StaticClass`, as `ProceduralGeometry` does. This rule also applies to internal headers and declarations in a `details` namespace.
- Call static helpers through their owning type.
- Use a free function when the calling convention needs a non-member, such as an ADL customization point. Keep file-local helpers with no natural owner in an unnamed namespace.
- Follow the [factory and helper naming rules](naming.md#factories-and-helpers).

## Ownership and lifetime

- Use RAII and the API's existing ownership types. Use `std::unique_ptr` for exclusive heap ownership and shared references such as `ModelRef` where callers share immutable data. In the Qt editor, follow parent ownership for widgets and use a receiver or context object for callbacks that borrow them.
- Prefer automatic storage when heap allocation is unnecessary. Use `std::make_unique` and `std::make_shared` to construct smart pointers. Return the factory expression directly when the return type can be constructed implicitly, including a conversion from a derived smart pointer to a base smart pointer or a wrapping `Result<T>`. Avoid redundant smart-pointer constructors and use `new` only when the ownership contract or an API requires it.
- Use references for required borrows. Use raw pointers only when necessary, such as nullable non-owning borrows, Qt parent-owned objects, or platform API interoperability. Use RAII ownership types for objects whose lifetime Starlight owns.
- Treat references, borrowed pointers, `std::span`, and `std::string_view` as views. Before storing a view or capturing it in deferred work, identify its owner and verify that the owner outlives every use. Give deferred work owned values when the caller's lifetime is too short.
- Respect thread affinity. Keep access to thread-affine objects on their owning thread, including destruction when the type requires it. Follow the existing synchronization and dispatch rules when crossing threads.

## Errors and state changes

- Keep Starlight error reporting exception-free. Return `sl::Result<T>` for recoverable failures. Create a failure with `Error::unexpected(code, message)`. Use an existing `kc::ErrorCode` for common errors such as `invalidArgument`, and an existing `sl::ErrorCode` for engine-specific errors. Say what input was invalid or what operation failed.
- Check a result before accessing its value. Return it directly when the result types match. When they differ, forward the failure with `Error::unexpected(result.error())` to preserve the original error. Use `{}` for a successful `Result<void>`.
- Do not store `Result<T>` or `Error` in object state unless the object's contract requires retaining an operation outcome. Handle or propagate errors when they occur and store the validated value. When a failure needs to remain observable after the operation returns, such as asynchronous asset creation or staged edits, document why it must be retained and how long it remains valid.
- Use `log::expect` for internal invariants such as engine-thread affinity. Keep `kc::unwrap` at deliberate fail-fast call sites such as sandbox setup. Where a dependency throws, preserve the existing boundary that translates the specific exception into the project's error type.
- Validate caller-supplied data before indexing, narrowing, or publishing state. Preserve the state the API promises to leave intact on failure. The entity registry, for example, stages component edits and publishes them on commit.

## Tests and verification

- Tests verify the intended production contract. When an approved change replaces or removes behavior, update or remove tests that describe the retired behavior. Investigate failures that still cover a supported guarantee as possible regressions.
- Add a test when it protects a distinct production guarantee, regression, or meaningful failure path. Check existing coverage first and extend a focused case when it already exercises the relevant scenario. Assert observable behavior through a normal entry point.
- Remove tests that only confirm their own setup, depend on incidental implementation details, or duplicate coverage without protecting another behavior. Preserve any distinct contract coverage the case provides. Flag unrelated test cleanup to the operator.
- Treat production code called only by tests as a design smell. Check for a real production use or public contract before keeping it. Put fixtures, test helpers, and test-only controls in test targets.
- Follow the [test naming rules](naming.md#tests).
- Put GoogleTest coverage next to the relevant subsystem tests and register new files in the matching CMake target. Use `ASSERT_*` for prerequisites and `EXPECT_*` for outcomes. For failure cases, check the error code and any state the operation promises to preserve.
- Follow the [verification scope](review.md#verification-scope) and use the [build and test guide](../build.md) for the relevant checks.
