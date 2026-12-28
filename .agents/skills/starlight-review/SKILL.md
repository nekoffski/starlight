---
name: starlight-review
description: Review a Starlight implementation, diff, commit range, or existing module without editing it. Assess correctness, regressions, test coverage, architecture, complexity, and C++ style, or focus on a requested dimension.
---

# Review Starlight code

Keep this pass read-only. Report in chat. Leave code, workspaces, task status, approvals and the backlog untouched. Follow [AGENTS.md](../../../AGENTS.md) and the [review guide](../../../docs/agents/review.md).

Choose the mode from the requested scope. A focus such as architecture or code style narrows either mode. If both modes are requested, separate their findings by mode and number them continuously across the whole report. Identify the associated change workspace when applicable.

## Change review

Review a diff, commit range or implementation against its baseline. Separate unrelated edits. If the work has already been committed, locate the relevant revisions or ask for the range when ambiguous. A clean working tree alone establishes no review coverage.

For a change workspace, read `spec.md`, the approved design, requested tasks and recorded checks in `plan.md`, and relevant epic constraints. Distinguish unfinished future tasks from defects in completed work.

Trace changed behavior through affected callers. Check for regressions, deviations from agreed behavior or design, new complexity and missing tests. Report problems introduced or exposed by the change. Leave unrelated pre-existing issues out.

## Existing code assessment

For a named module, file or other existing scope, evaluate the current contracts, callers and tests even when there is no diff or workspace. Examine ownership, dependencies, correctness, maintainability and opportunities to remove complexity. Include pre-existing problems. Compare proposed improvements with keeping the current design and identify the affected callers and tests.

## Report

Lead with numbered findings ordered by impact. Cite file and line or symbol, explain the triggering scenario or maintenance cost, and suggest the smallest useful correction. Distinguish defects, documented violations and optional improvements. Link applicable rules. When assessing complexity, explain the main sources of growth and estimate net reductions where practical.

If there are no findings, say so. State coverage, assumptions, checks and gaps. Separate recorded results from anything independently verified. Leave fixes to the implementer or the operator's selected follow-up. Acceptance remains with the operator.
