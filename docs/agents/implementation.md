# Implementing Starlight code

Apply these policies to all coding work. For a direct request, work from the requested outcome. If the request targets a change workspace, follow the [change workflow](change-workflow.md) for approval, task selection and progress tracking.

## Establish scope

- Inspect the worktree and preserve unrelated edits. Trace the relevant code, callers, contracts and tests. Follow the applicable [repository guides](../../AGENTS.md#guides).
- For selected review findings, verify each against the current code. Explain any finding that no longer applies and leave unselected work alone.
- Identify what should change and what must remain stable. Preserve observable behavior and failure cases during refactoring. For style-only work, preserve responsibilities, ownership, interfaces and dependency direction.

## Implement and verify

1. Make coherent, scoped edits. Establish regression coverage where behavior is at risk. For a breaking change, material design deviation or expansion of scope, explain the impact and pause the affected work for the operator's decision.
2. Review each coherent diff against the intended behavior using the [review guide](review.md). Run focused checks using the [verification scope](review.md#verification-scope) and [build guide](../build.md). When the operator requests independent review, provide the intended behavior, approved design if present, diff and check results.
3. Assess findings from self-review and any independent review on their merits. Resolve in-scope issues, review the fixes and rerun checks whose evidence the fixes could invalidate. Reuse valid evidence and consolidate broad checks after fixes converge.
4. Report what changed, how it satisfies the request, checks and results, and remaining gaps. Account for each selected finding. Distinguish observed results from assumptions.
