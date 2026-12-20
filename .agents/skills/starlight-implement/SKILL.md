---
name: starlight-implement
description: Implement selected tasks from an approved Starlight change workspace and record code review findings and verification.
---

# Starlight implement

Follow the [change workflow](../../../docs/agents/change-workflow.md). Read `spec.md` and `plan.md` in the workspace the operator identifies. Confirm the current design and task plan have the operator's approval and that the request identifies the work to implement. Record approval if the operator gives it in this request.

1. Inspect the worktree and follow [AGENTS.md](../../../AGENTS.md) and the guides that apply to the code. Work through the requested tasks in dependency order. For a material design deviation, scope change, or breaking change, explain the impact and pause the affected work for the operator's decision.
2. After each coherent task, inspect its diff using the [review guide](../../../docs/agents/review.md) and run its focused planned checks. Apply the [verification scope](../../../docs/agents/review.md#verification-scope), reusing valid results and running planned broad checks after the implementation and review converge. Resolve in-scope findings. When the operator asks for an independent review, give the reviewer the spec, approved design, diff, and check results, then address their findings.
3. Record what changed, the checks and results, and any gaps in `plan.md`. Check off verified tasks and leave unverified or blocked tasks visible. At handoff, report how the change meets its acceptance criteria and what still needs the operator's review.
