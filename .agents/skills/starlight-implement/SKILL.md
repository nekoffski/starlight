---
name: starlight-implement
description: Implement selected tasks from an approved Starlight change workspace and record code review findings and verification.
---

# Starlight implement

Follow the [change workflow](../../../docs/agents/change-workflow.md). Read `spec.md` and `plan.md` in the workspace the operator identifies. Confirm the current design and task plan have the operator's approval and that the request identifies the work to implement. Record approval if the operator gives it in this request.

1. Inspect the worktree and follow [AGENTS.md](../../../AGENTS.md) and the guides that apply to the code. Work through the requested tasks in dependency order. For a material design deviation, scope change, or breaking change, explain the impact and pause the affected work for the operator's decision.
2. When a change is likely to reach about 500 changed lines of production code (additions plus deletions, excluding tests), split it into coherent slices the operator can review separately. Implement necessary helpers and other prerequisites first, then wire the behavior through its normal entry points. Keep each intermediate state buildable. If splitting would add more work or require temporary scaffolding, keep the change together and explain why to the operator.
3. After each coherent task, inspect its diff using the [review guide](../../../docs/agents/review.md) and run its planned checks. Resolve in-scope findings. When the operator asks for an independent review, give the reviewer the spec, approved design, diff, and check results, then address their findings.
4. Record what changed, the checks and results, and any gaps in `plan.md`. Check off verified tasks and leave unverified or blocked tasks visible. At handoff, report how the change meets its acceptance criteria and what still needs the operator's review.
