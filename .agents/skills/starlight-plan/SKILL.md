---
name: starlight-plan
description: Turn an active Starlight proposal and its research into a reviewable design and a checklist of verifiable implementation tasks.
---

# Starlight plan

Follow the [change workflow](../../../docs/agents/change-workflow.md). Read the selected workspace's `spec.md`, relevant research notes, and the actual call paths. Follow the [design guidelines](../../../docs/agents/design-guidelines.md) and [engine invariants](../../../docs/agents/engine-invariants.md).

1. Resolve material scope or acceptance questions with the operator and update `spec.md` with agreed decisions.
2. Prepare `plan.md` with a **Design** section. Show a representative call flow, proposed interface and type names, ownership and lifetimes, files to add, change, or remove, and the tests to add, update, or retire. Explain the main trade-off and walk through one plausible follow-up change.
3. Add a **Tasks** checklist with stable IDs. Give each task a concrete outcome and proportionate verification using the [verification scope](../../../docs/agents/review.md#verification-scope). Identify focused checks for intermediate tasks and consolidate any broad checks at the end of the plan. Include native editor or GPU checks when the changed behavior requires them. Order tasks by their dependencies and keep the code coherent between tasks.
4. Ask the operator to review the design and tasks. Put the approval status in `plan.md` and record approval only when given for that design and task plan. On revision, keep unaffected task IDs and verified progress. Present material changes for renewed approval.
