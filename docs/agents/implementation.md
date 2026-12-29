# Implementing Starlight code

Apply these policies to all coding work. For a direct request, work from the requested outcome. If the request targets a change workspace, follow the [change workflow](change-workflow.md) for approval, task selection and progress tracking.

## Establish scope

- Inspect the worktree and preserve unrelated edits. Trace the relevant code, callers, contracts and tests. Follow the applicable [repository guides](../../AGENTS.md#guides).
- For selected review findings, verify each against the current code. Explain any finding that no longer applies and leave unselected work alone.
- Identify what should change and what must remain stable. Preserve observable behavior and failure cases during refactoring. For style-only work, preserve responsibilities, ownership, interfaces and dependency direction.

## Implement and verify

1. Make coherent, scoped edits. For a breaking change, material design deviation or expansion of scope, explain the impact and pause the affected work for the operator's decision.
2. Read and apply the [review guide](review.md) to each coherent diff against the intended behavior. Choose [focused checks](review.md#verification-scope) for the outcome and reuse valid results across related edits.
3. Assess findings from self-review and any requested independent review on their merits. Resolve in-scope issues and [review the fixes](review.md#resolve-and-report-findings).
4. Report what changed, how it satisfies the request, checks and results, and remaining gaps. Account for each selected finding. Distinguish observed results from assumptions.
