# Reviewing Starlight code

Review the requested scope against the agreed behavior and trace a representative call from its entry point to the result. For a proposal, use `spec.md` and the approved `plan.md` as the review baseline. Follow the [C++ style guide](cpp.md), [design guidelines](design-guidelines.md), and [engine invariants](engine-invariants.md) for the areas touched.

## Review coverage

1. For a module, identify the relevant declarations, definitions, callers and tests. For a commit range, inspect its complete diff including deletions and renames. For working tree changes, list the files in scope with `git status --short --untracked-files=all`. Inspect the staged and unstaged changes and read new files in full. A standard Git diff omits untracked files.
2. Read the formatted source against the applicable guides. Check logical spacing, direct includes, use of the [kcore filesystem wrappers](cpp.md#filesystem-access) and unexplained constants by hand. For editor changes, compare new controls and icons with the [editor visual guidelines](editor-visuals.md), the theme and nearby panels before checking rendered output.
3. Before reporting coverage, reconcile the files inspected with the list from step 1. Report any gaps separately from build, test and formatting results.

## Modern C++ and correctness

- Use the supported C++23 language and library features where they make the contract clearer or prevent mistakes. Look for opportunities to express ownership with RAII and value semantics, model distinct states with types, and make invalid states harder to represent. Preserve the project's `Result<T>` and `Error::unexpected` convention for recoverable failures.
- Flag manual resource or lifetime management, untyped data, opaque flags, unchecked narrowing, and macros where a typed C++ facility makes the code clearer or safer. Keep C and platform interop at the appropriate boundary. Judge template, concept, and ranges usage by the guarantees and readability it gives callers.
- Check the real success and failure paths. Look for incomplete cleanup, invalidated borrows, thread-affinity violations, and state published before validation or completion.

## Architecture and maintainability

- Check the [structure of functions in scope](cpp.md#function-structure). Review functions exceeding 50 lines of code for decomposition, and look for mixed levels of abstraction, deep nesting, and distinct steps that would benefit from named helpers.
- Trace ownership, wiring, data flow and teardown. For each significant dependency, identify the consumer, provider and required capability. Distinguish runtime calls from compile-time dependencies. Check [module boundaries](engine-invariants.md#module-boundaries) and [internal dependencies](engine-invariants.md#dependencies-inside-a-module), including indirect references and cycles.
- Ask whether the chosen layer owns the responsibility and lifetime. Even for permitted dependencies, consider passing data or a narrower contract. Check [patterns and antipatterns](design-guidelines.md#patterns-and-antipatterns) for split invariants, leaked implementation details and hidden ordering requirements. Flag duplicated sources of truth, sideways or upward dependencies that cross a boundary, and callers that have to construct or know about unrelated collaborators.
- Inspect free functions in scope for an owning type. For groups of stateless declarations in a header, including internal headers, check whether they belong on an existing type or a focused `kc::StaticClass`. For file-local helpers, check whether they should be private static members. Apply the [static helper rules](cpp.md#static-helpers-and-factories) when deciding whether a non-member is appropriate.
- Assess complexity across production code and tests. For a diff, account for additions and removals and trace significant growth to required behavior. Consider line counts, types, interfaces, code paths and dependencies. For existing code, assess the same costs in the requested scope.
- Look for existing domain owners, contracts, implementations and test fixtures that could replace duplicated policy, repeated validation, wrappers, redundant state or speculative abstractions. Consolidate only where responsibilities and reasons for change align. Identify affected files and callers, what can be removed or reused, and the likely net cost including tests. Preserve readability, ownership, boundaries and coverage.
- Compare each proposal with the strongest reason to keep the current design. Walk a plausible follow-up through both designs and compare callers, lifetimes, modules and tests. Flag changes that spread unrelated edits across layers. Drop speculative abstractions and label challenges to documented boundaries as design proposals.

## Code style

- Compare declarations and definitions with nearby code. Respect documented exceptions. Review [logical grouping and blank lines](cpp.md#formatting-and-files) by hand. Within functions, separate distinct steps with a single blank line and keep coherent steps together. In headers and between definitions, explain which groups a spacing change clarifies.
- Apply the [naming guide](naming.md) to types, methods, files and other identifiers. Compare each type's name with its actual use. Show proposed renames alongside current names and nearby identifiers at a representative call site. Explain the distinction gained and flag any impact on callers.
- Review comments, direct includes, expressions, control flow, helpers and factories. Check [types and interfaces](cpp.md#types-and-interfaces), const usage, local resources, filesystem APIs and [error handling](cpp.md#errors-and-state-changes) against the existing contract. Apply test conventions where relevant. Group repeated issues with representative locations and counts when known.

## Verification scope

Select the smallest checks that establish the changed production behavior and affected callers. During implementation and review fixes, build affected targets incrementally and run focused tests. Consolidate broader verification after the implementation and review converge. Repeat a completed check when subsequent changes could invalidate its evidence.

| Change | Default checks |
| --- | --- |
| Formatting, comments, identifier or source renames | Check changed files and compile affected targets when code or includes change. |
| Internal refactor | Build affected targets and run tests of the changed contracts and callers. |
| Engine behavior | Run affected subsystem tests and focused coverage of changed guarantees and failure paths. |
| Editor layout or interaction | Run focused editor tests and inspect the changed flow using the [visual guidelines](editor-visuals.md#verification-before-handoff). |
| Rendering behavior | Run relevant GPU readbacks or rendered-output checks. |
| Build dependencies, component switches, engine/application boundaries | Verify the affected configurations, including default and engine-only where specified by the [build guide](build-system.md). |
| Broad cross-module behavior change | Run relevant focused checks during implementation and one complete suite against the reviewed result. |

Use the [build and test commands](../build.md) for the applicable configuration. When a planned check requires native windows or GPU access, use the authorized execution scope that provides them from the start. Read skip results as verification gaps and report them accurately, including individual skipped cases inside an aggregate test.

Record the checks and remaining gaps. Widen verification when evidence identifies another affected contract, a failure, or a material dependency change.

## Verification and review findings

- Apply the [C++ test guidelines](cpp.md#tests-and-verification). For each test in scope, identify the production guarantee or regression it covers. Flag redundant cases, assertions that only verify test setup, inconsistent suite or case names, and test-only production paths. Check the relevant failure and lifecycle cases as well as the normal call path.
- For each test dependency in scope, identify who owns the behavior under test. Review both the code and the [CMake target wiring](build-system.md#test-target-ownership). Repeat this check on review fixes that introduce a dependency before marking the finding resolved.
- Put findings in order of impact. For each, cite the affected file and location, explain the concrete failure or maintenance cost, and suggest a focused correction. When calling something a rule violation, identify the applicable instruction and check that it covers the file and behavior under review. Label design suggestions separately. Report checks, results, and remaining gaps even when there are no findings.

An independent reviewer receives the intended behavior, approved design if there is one, diff, and checks already run. The review pass is read-only. The implementation agent resolves in-scope findings, and the operator decides acceptance.
