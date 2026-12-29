# Reviewing Starlight code

During implementation, review each coherent diff against the requested outcome. For an independent review, give the reviewer the intended behavior, approved design if present, diff or commit range and recorded checks. The reviewer reports in chat and leaves code, workspaces and task status untouched. For a focused architecture or code style audit, use the [matching specialist](../../AGENTS.md#skills) and stay within its scope.

## Review coverage

1. Identify the behavior that changes and the guarantees callers still rely on. For planned work, read `spec.md`, the approved design, the requested tasks and recorded checks in `plan.md`, and any linked epic constraints. Judge completed work against its task boundary.
2. For local work, run `git status --short --untracked-files=all`. Inspect staged and unstaged diffs and read new files in full. For committed work, inspect the requested range including deletions and renames. For an existing scope, locate the declarations, definitions, callers and tests. Resolve an ambiguous scope or baseline before drawing conclusions.
3. Separate unrelated edits. For a change, report issues it introduces or exposes. For existing code, include pre-existing issues. Reconcile what you inspected with the requested scope and report gaps separately from build, test and formatting results.

## Trace the behavior

- Start at a real caller. Follow one input through validation, state changes and the result the caller observes. Compare the old and new paths. For a refactor, look for a caller that could tell the difference.
- Where an operation can fail after work starts, pick a realistic failure. Trace the error back to the caller. What has already changed? What must still be usable? Check cleanup and the next retry against the [error contract](cpp.md#errors-and-state-changes). For example, when a reload fails, check whether the editor can still use the unsaved scene. A test that checks only the error would miss lost edits.
- When data escapes a call, identify its owner and last use. Follow stored views and callbacks through replacement, cancellation and shutdown. At a thread boundary, check who can access and destroy the object and when the caller can rely on completion. For example, trace a queued frame while the live scene changes using the [engine invariants](engine-invariants.md).
- For editor changes, compare new controls and icons with the theme and nearby panels, then exercise the affected interaction using the [editor visual guidelines](editor-visuals.md).

## Challenge the design

For changes to responsibilities, ownership or dependencies, read the [design guidelines](design-guidelines.md) and check the affected boundaries against the [engine invariants](engine-invariants.md).

- For each new dependency, identify the caller, the provider and the operation the caller needs. Follow includes and target wiring as well as runtime calls. Ask which layer should own the decision and whether the caller could pass the result instead. For example, if a renderer reads scene state to decide what to draw, check whether the scene can make that decision when building the render request.
- Look for an existing owner before accepting a new type, helper or fixture. Compare the change with nearby implementations and reuse established interfaces, error contracts and ownership models where they still fit. Explain any justified departure.
- For a new abstraction, try removing it. Identify what guarantee, lifetime or translation would be lost and what the callers and tests would have to do instead. Walk one plausible follow-up through both designs when the choice affects a public interface or crosses a module boundary. Recommend the smaller design when it preserves the guarantees.

## Read the code in context

Read the full [C++ style guide](cpp.md) and [naming guide](naming.md) for C++ changes. Apply each relevant section to the formatted source, including tests. Check documented exceptions before raising a violation.

- Compare each changed declaration with its definition and a real use. At the call site, can the reader tell what the operation does, which values it borrows or consumes and how it can fail? For a confusing name, show the current and proposed calls side by side and identify affected callers.
- Read a changed function one step at a time. Mark where the purpose changes and inspect the grouping by hand. Explain which steps a blank line would separate or unite. Before extracting a helper, name its inputs, result and owner and check which invariant must stay together.
- Compare the formatted file with its neighbors. Check direct includes against symbols actually used and trace new helpers to their callers. For style-only work, preserve the current behavior and design.
- Try a concrete counterexample at each changed guard or conversion. If a calculation moves out of a conditional, which inputs now reach it? If a helper changes the error type, which caller sees the difference? Check the source against the full applicable rule before suggesting a fix.

## Verification scope

Choose one check that would fail for the likely regression. Reuse valid results across tasks, fixes and independent review. **Stop when the changed behavior is covered.**

- For docs or comments, inspect the diff and check affected links or examples. For formatting, check the changed files. For compile-only changes, build the affected target incrementally.
- For behavior changes and refactors, run the closest existing case using a test filter. Identify the assertion that would catch the regression. Extend a [focused test](cpp.md#tests-and-verification) only for a missing guarantee. Check [target ownership](build-system.md#test-target-ownership) if test dependencies change.
- For visible editor changes, follow the [visual checks](editor-visuals.md#verification-before-handoff). For rendered output, choose the relevant GPU readback or image check. For build changes, check the affected [configurations](build-system.md).
- Widen the run only for a specific uncovered risk, an unexplained failure or an explicit requirement. Reserve full suites for explicit requirements or changes whose impact cannot be isolated. Run them once after the affected work settles. Repeat a check only when a later edit could invalidate its result.

Use the [build guide](../build.md) for commands. Count skipped cases as gaps, including skips inside a passing aggregate.

## Resolve and report findings

For an independent review, order findings by impact and number them. Cite the file and line or symbol, the triggering case and its consequence, and the smallest useful correction. Link the exact instruction for a documented violation. Separate defects, rule violations and design suggestions. Group repeated instances with representative locations and a count when known.

The implementer resolves in-scope findings from self-review and any requested independent review. Inspect the corrected diff and revisit the affected callers. Bring material changes of scope or design to the operator. The operator decides acceptance.

State coverage, checks, results and gaps even when there are no findings. Distinguish results supplied by the implementer from checks the reviewer ran. For approved tasks, the implementer records findings and verification in `plan.md`.
