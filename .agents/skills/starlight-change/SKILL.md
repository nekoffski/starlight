---
name: starlight-change
description: Propose, plan, revise, inspect, resume, or explicitly close a Starlight change, either standalone or linked to an epic.
---

# Starlight change

Follow the [change workflow](../../../docs/agents/change-workflow.md). For an existing change, read its `spec.md`, any `plan.md` and relevant research. For a requested or linked [epic entry](../../../docs/agents/change-workflow.md#epics), check the epic, entry and dependencies. Reuse an active workspace and verify its link.

For a status request, report the outcome sought, open decisions, approval status, verified progress, gaps and next step without editing files. When resuming, continue from the requested stage. Give the operator the workspace path.

## Propose

For a new change, choose a short name and create `agent-out/changes/<name>/spec.md`. For an epic entry, record the two-way link and carry the entry's outcome and shared constraints into the spec.

Inspect the relevant code and guides. Record the outcome, scope, observable acceptance criteria, agreed decisions and open questions. Separate assumptions from agreements and keep evidence with the decision it informs. Raise breaking changes and questions that materially affect the outcome, scope or acceptance with the operator.

Continue through design and tasks when the requirements are clear. Stop at an earlier stage when requested. For a proposal-only request, return the spec path and the open questions.

## Design and plan

Resolve material scope and acceptance questions with the operator and update `spec.md` with the agreed decisions. Trace the actual call paths. Follow the [design guidelines](../../../docs/agents/design-guidelines.md) and [engine invariants](../../../docs/agents/engine-invariants.md).

1. Prepare `plan.md` with a **Design** section. Show a representative call flow, proposed interface and type names, ownership and lifetimes, files to add, change, or remove, and the tests to add, update, or retire. Explain the main trade-off and walk through one plausible follow-up change.
2. Add a **Tasks** checklist with stable IDs in dependency order. Keep the code coherent between tasks. Give each task an observable outcome. Use the [verification scope](../../../docs/agents/review.md#verification-scope) to choose the smallest checks that cover those outcomes. List a shared check once after the last task that could invalidate it and reference it from the covered tasks.
3. Present the design and tasks for review. If the operator wants to settle the design first, wait to prepare tasks. Record approval in `plan.md` only for what the operator explicitly approves. Implementation can begin only when the operator approves both design and tasks and requests implementation.

## Revise

Update the affected spec decisions and plan sections, including agreed research conclusions. Preserve unaffected task IDs and valid verification results. If scope, design assumptions or tasks change materially, mark affected approvals pending and present the revision for renewed approval.

## Close

Only close a named workspace on explicit request. An explicit request to accept and close it counts as both decisions.

If retrying a linked closure after the workspace was removed, follow the [handoff recovery rule](../../../docs/agents/change-workflow.md#epic-handoff) and stop.

1. Resolve the named workspace in the current checkout. It must be a real, direct child of `agent-out/changes/` inside the repository. Check the target and its parent directories for symlinks. Check for tracked or unrelated files before removing anything.
2. Read `spec.md` and `plan.md`. Confirm the operator accepted the implementation and every acceptance item has a result, an agreed deferral, or an explicit decision to skip it. A check the operator declines is settled. Do not mark it as passed. Confirm that documentation or other follow-ups requested before closure are done. If anything is unresolved, report it and keep the workspace for review.
3. Record only code improvements the operator agreed to defer in [docs/todo.md](../../../docs/todo.md). For a linked change, complete and verify the [epic handoff](../../../docs/agents/change-workflow.md#epic-handoff) before removal. Keep the workspace if the handoff fails.
4. Remove only the named workspace folder after these checks and verify that it is gone. Only then clear the retained workspace path from the linked roadmap entry, preserving its result. Report the closure and any recorded deferrals.
