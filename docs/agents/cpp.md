# Starlight C++ style

Use C++23 and follow the conventions of the subsystem you are editing. Match an existing API's types and ownership model when extending it. Follow the [naming guide](naming.md) for identifiers and files.

## Formatting and files

- Use the repository's [`.clang-format`](../../.clang-format) and format the files you change. Keep braces on control-flow bodies. Run clang-format in dry-run mode with warnings treated as errors for a focused check. Use `make fmt-check` for all tracked and non-ignored untracked C++ and Objective-C++ files.
- Separate distinct steps within a function with one blank line. Group statements by purpose. Keep initialization, composition, event wiring and initial refresh in distinct groups when constructing widgets. Review the grouping after formatting.
- Leave one blank line after the opening namespace and before its closing comment. Keep consecutive namespace openings together. Separate friend declarations, internal types, constructors and destructors, other method groups and data members with one blank line. Leave one blank line after `Q_OBJECT`. Keep each access label with its first declaration.
- Put friend declarations and private nested types at the top of a `class`, before `public:`. Use the default private access there. Within each access section, put methods before data members. Preserve member initialization order and the visibility of public nested types.
- Register new compiled sources in the owning CMake target.
- Use `#pragma once`. Include the matching header first in its implementation file, then follow the local include grouping. Include each direct dependency in the file that uses it. Forward-declare a type when an incomplete declaration suffices. Avoid relying on transitive includes.
- Keep engine code in `sl`, demo code in `sl::sandbox`, and editor code in `sl::editor`. Use an unnamed namespace for file-local constants and free helpers with no natural owning type.

## Filesystem access

- Use [`kc::Path` and `kc::FileSystem`](../../external/kcore/include/kcore/io/FileSystem.hh) for paths and filesystem operations in production code and tests. Convert framework strings at the boundary. Keep raw filesystem APIs, including `std::filesystem` and file streams, out of Starlight code.
- Check filesystem results and choose operations that enforce the required creation, replacement and failure guarantees. Add missing filesystem capabilities to kcore.

## Expressions and control flow

- Use `not` for logical negation. Keep `!=` for inequality.
- Name intermediate values when a calculation, nested call or conditional makes a statement hard to read. Compute complex field values and arguments before the call. Keep aggregate initializers easy to scan, give each value a name that conveys its purpose and preserve short-circuit evaluation. Keep simple expressions inline.
- When an `if` condition wraps after formatting, prefer extracting the calculation into a named local or a focused helper. Keep short-circuit guards ahead of calculations that depend on them.
- For nested aggregate initializers, add a trailing comma after the last element of each list that needs one entry per line. Check the result after formatting. Name a nested value separately if indentation still obscures which fields belong together.
- Give multi-line lambdas a local name when nesting them inside another call obscures the operation. For example, define `drawMove` before passing it to `WorkspaceIcon::draw`.
- Use `constexpr` whenever possible for variables, functions and constructors that support constant evaluation. Use `static_assert` to verify compile-time behavior when it forms part of the contract.
- Avoid magic constants. Derive counts and sizes from their source when possible. Otherwise, define a named constant beside the contract it describes and reuse it across callers and tests.

## Function structure

- Keep functions and methods small and focused on one observable purpose. Keep steps that protect the same invariant together.
- Keep orchestration at a consistent level of abstraction. Extract cohesive steps into meaningfully named helpers when their inputs, results, and effects can be expressed clearly. Follow the [static helper rules](#static-helpers-and-factories) when choosing where they belong.
- Prefer early returns for validation and failure paths when they simplify the main path and reduce nesting.
- Review function bodies exceeding 50 lines of code (excluding blank lines and comments) for opportunities to decompose them. Keep a longer cohesive algorithm or operation together when extraction would obscure its control flow, state changes, or invariants.

## Comments

- Comment complex algorithms and non-obvious blocks where they are implemented. Explain the assumptions, ordering constraints and reasoning behind calculations that affect correctness.
- Document caller-visible guarantees at the declaration when the interface needs context. State relevant lifetime, thread ownership and completion guarantees.
- Keep comments focused on the reason, constraint, or guarantee that a reader needs. Update them when the relevant behavior changes.

## Types and interfaces

- Match the surrounding API's types and use the engine's established aliases where width or domain meaning matters. Preserve standard-library and platform types at their boundaries.
- Use Starlight's math type aliases from [`Math.hh`](../../src/engine/starlight/math/Math.hh) for concrete vector, matrix, and quaternion types. Add a matching alias when a required dimension or scalar type is missing. Spell underlying library types directly where needed to define aliases or generic math templates.
- Always mark constructors that take arguments `explicit`, including private and multi-argument constructors. Use direct initialization at call sites.
- Use input structs for functions and methods with complex parameter lists, especially when several related values, repeated types, or options make positional arguments difficult to understand. Group inputs by their domain meaning and use designated initializers at call sites to make each value's purpose explicit. Keep required inputs and their ownership and lifetime guarantees clear.
- Give plain data descriptions meaningful member defaults and use designated initializers where field names clarify a call. Use a checked factory to validate required invariants before construction.
- Use `enum class` for named modes and `std::variant` for alternatives with distinct payloads.
- Use `Opt<T>` for genuine absence. Name alternative modes explicitly and keep mode-specific data with the corresponding alternative to prevent invalid combinations.
- Prefer default arguments whenever the default can be expressed at the declaration. When the default depends on instance state or another argument, use an overload that computes the value and delegates to the overload that takes it explicitly. Never use an `Opt<T>` parameter to select a default.
- Never use output or input/output parameters. Return computed values by value. For multiple related outputs, return a named value type with meaningful fields.
- Do not return `Result<Opt<T>>` or an equivalent nested result and optional. It forces callers to unwrap twice to reach the value. Use `Opt<T>` when a miss is the only empty outcome. When a query can also fail, separate fallible preparation from lookup or return `Result<void>` from the operation that applies the outcome. Keep a successful miss distinct from an error. Avoid adding a wrapper solely to hide the nesting.
- Make mutability visible with `const`. Use a value when a call takes ownership of an object it can move into place, a `const` reference for a read-only object borrow, and `std::span<const T>` for a read-only contiguous range. Use `auto` where the initializer makes the type clear or its spelling adds no useful information.
- Use concepts to express the operations and type properties that a template requires from its arguments.

## Static helpers and factories

- Put a stateless operation on the type that owns its contract. Use a private `static` member when it is an implementation detail of that type.
- Group related stateless operations declared in a header as public static members of their owning type. When there is no existing owner, use a focused type derived from `kc::StaticClass`. Apply this rule to internal headers and declarations in a `details` namespace.
- Call static helpers through their owning type.
- Use a free function when the calling convention requires a non-member. Keep file-local helpers with no natural owner in an unnamed namespace.
- Follow the [factory and helper naming rules](naming.md#factories-and-helpers).

## Ownership and lifetime

- Use RAII and the existing ownership types of the API. Use `std::unique_ptr` for exclusive heap ownership and shared references for shared immutable data. In the Qt editor, follow parent ownership for widgets and use a receiver or context object for callbacks that borrow them.
- Prefer automatic storage when heap allocation is unnecessary. Use `std::make_unique` and `std::make_shared` to construct smart pointers. Return the factory expression directly when the return type supports implicit conversion. Avoid redundant smart-pointer constructors and use `new` only when the ownership contract or an API requires it.
- Use references for required borrows. Reserve raw pointers for nullable borrows and APIs that require pointer semantics. Use RAII ownership types for objects whose lifetime Starlight owns.
- Return `Opt<T>` by value when the caller needs an independent selection. For example, a render request builder keeps the selected texture and sampler alive after the scene clears them. Use `const T*` for a read-only borrow that may be absent. Reserve `const Opt<T>&` for callers that need to observe the optional itself. Document how long that reference stays valid.
- Treat references, borrowed pointers, `std::span`, and `std::string_view` as views. Before storing a view or capturing it in deferred work, identify its owner and verify that the owner outlives every use. Give deferred work owned values when the caller's lifetime is too short.
- Respect thread affinity. Keep access to thread-affine objects on their owning thread, including destruction when the type requires it. Follow the existing synchronization and dispatch rules when crossing threads.

## Errors and state changes

- Keep Starlight error reporting exception-free. Return `sl::Result<T>` for recoverable failures. Construct failures with `Error::unexpected`. Use existing `kc::ErrorCode` values for common errors and `sl::ErrorCode` values for engine-specific errors. Identify the invalid input or failed operation.
- Check a result before accessing its value. Return it directly when the result types match. When they differ, forward the original error with `Error::unexpected`. Return `{}` for a successful `Result<void>`.
- Handle or propagate errors when they occur and store the validated value. Store `Result<T>` or `Error` in object state only when the contract requires retaining an operation outcome. Document the reason and the lifetime of the retained outcome.
- Use `log::expect` for internal invariants. Reserve `kc::unwrap` for deliberate fail-fast operations. Translate dependency exceptions at the established error boundary.
- Validate caller-supplied data before indexing, narrowing or publishing state. Stage related changes together when the operation guarantees atomicity. Preserve the state the API promises to leave intact on failure.

## Tests and verification

- Tests verify the intended production contract. When an approved change replaces or removes behavior, update or remove tests that describe the retired behavior. Investigate failures that still cover a supported guarantee as possible regressions.
- Add a test when it protects a distinct production guarantee, regression, or meaningful failure path. Check existing coverage first and extend a focused case when it already exercises the relevant scenario. Assert observable behavior through a normal entry point.
- Remove tests that only confirm their own setup, depend on incidental implementation details, or duplicate coverage without protecting another behavior. Preserve any distinct contract coverage the case provides. Flag unrelated test cleanup to the operator.
- Treat production code called only by tests as a design smell. Check for a real production use or public contract before keeping it. Put fixtures, test helpers, and test-only controls in test targets.
- Follow the [test naming rules](naming.md#tests).
- Put GoogleTest coverage next to the relevant subsystem tests and register new files in the matching CMake target. Use `ASSERT_*` for prerequisites and `EXPECT_*` for outcomes. For failure cases, check the error code and any state the operation promises to preserve.
- Follow the [verification scope](review.md#verification-scope) and use the [build and test guide](../build.md) for the relevant checks.
