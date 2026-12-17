# Reviewing Starlight code

Review the changed code against the agreed behavior and trace a representative call from its entry point to the result. For a proposal, use `spec.md` and the approved `plan.md` as the review baseline. Follow the [C++ style guide](cpp.md), [design guidelines](design-guidelines.md), and [engine invariants](engine-invariants.md) for the areas touched.

## Review coverage

1. List the files in scope with `git status --short --untracked-files=all`. Inspect the staged and unstaged changes and read new files in full. A standard Git diff omits untracked files.
2. Read the formatted source against the applicable guides. Check logical spacing, direct includes, use of the [kcore filesystem wrappers](cpp.md#filesystem-access) and unexplained constants by hand. For editor changes, compare new controls and icons with the [editor visual guidelines](editor-visuals.md), the theme and nearby panels before checking rendered output.
3. Before marking a task reviewed, reconcile the files inspected with the list from step 1. Report any gaps separately from build, test and formatting results.

## Modern C++ and correctness

- Use the supported C++23 language and library features where they make the contract clearer or prevent mistakes. Look for opportunities to express ownership with RAII and value semantics, model distinct states with types, and make invalid states harder to represent. Preserve the project's `Result<T>` and `Error::unexpected` convention for recoverable failures.
- Flag manual resource or lifetime management, untyped data, opaque flags, unchecked narrowing, and macros where a typed C++ facility makes the code clearer or safer. Keep C and platform interop at the appropriate boundary. Judge template, concept, and ranges usage by the guarantees and readability it gives callers.
- Check the real success and failure paths. Look for incomplete cleanup, invalidated borrows, thread-affinity violations, and state published before validation or completion.

## Architecture and maintainability

- Ask whether the chosen layer owns the responsibility and lifetime. Trace new dependencies to their actual callers. Flag duplicated sources of truth, sideways or upward dependencies that cross a boundary, and callers that have to construct or know about unrelated collaborators.
- Inspect added or changed free functions for an owning type. For groups of stateless declarations in a header, including internal headers, check whether they belong on an existing type or a focused `kc::StaticClass`. For file-local helpers, check whether they should be private static members. Apply the [static helper rules](cpp.md#static-helpers-and-factories) when deciding whether a non-member is appropriate.
- Walk through one plausible follow-up grounded in the subsystem. Evaluate which callers, modules, and tests would change. Raise a design issue when a local extension would force edits through unrelated layers or repeat the same decision in multiple places. Prefer the smallest design that keeps the right boundary.
- Check that the implementation fits nearby code. Reuse the established vocabulary, interfaces, error contracts, and ownership model where they still express the right behavior. Distinguish similar types by what they do, what they own, or what they guarantee. Surface a justified departure from an existing pattern to the operator.

## Verification and review findings

- Apply the [C++ test guidelines](cpp.md#tests-and-verification). For each new test, identify the production guarantee or regression it covers. Flag redundant cases, assertions that only verify test setup, inconsistent suite or case names, and test-only production paths. Check the relevant failure and lifecycle cases as well as the normal call path.
- For an added or changed test dependency, identify who owns the behavior under test. Review both the code and the [CMake target wiring](build-system.md#test-target-ownership). Repeat this check on review fixes that introduce a dependency before marking the finding resolved.
- Put findings in order of impact. For each, cite the affected file and location, explain the concrete failure or maintenance cost, and suggest a focused correction. When calling something a rule violation, identify the applicable instruction and check that it covers the file and behavior under review. Label design suggestions separately. Report checks, results, and remaining gaps even when there are no findings.

An independent reviewer receives the intended behavior, approved design if there is one, diff, and checks already run. The review pass is read-only. The implementation agent resolves in-scope findings, and the operator decides acceptance.
