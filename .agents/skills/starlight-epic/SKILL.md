---
name: starlight-epic
description: Create, resume, revise, advance, or close a Starlight epic when the operator wants to coordinate several independently planned changes toward one outcome.
---

# Starlight epic

Follow the [change workflow](../../../docs/agents/change-workflow.md#epics). Use the requested operation only. A status request leaves the workspaces untouched.

- **Create.** Inspect the relevant code and discuss the intended result, constraints and how to judge success. Create `agent-out/epics/<name>/epic.md` and `roadmap.md`. Propose a sequence of observable outcomes. For visual work, identify a reference scene or view and where comparing intermediate results would help. Present the direction and roadmap for review.
- **Resume or revise.** Read both files and inspect any active change's spec and plan. Summarize accepted results, work in progress, blockers and the next eligible change. Use new evidence to refine pending entries. Preserve stable IDs and past results. Bring changes to agreed scope or direction to the operator. When an agreed revision invalidates an active design or task plan, mark the affected approvals pending in each affected `plan.md` and record why. Pause affected implementation until renewed approval.
- **Advance.** When asked to start an eligible entry, follow the [ordinary change cycle](../../../docs/agents/change-workflow.md#from-proposal-to-close) with the epic path and entry ID. Resume an existing linked workspace if present.
- **Close.** On an explicit request to close a named epic, follow the [handoff recovery rules](../../../docs/agents/change-workflow.md#epic-handoff) for retained paths. Compare active links with their specs and accepted entries with their saved results. Stop if a link is unresolved or a change remains open. Review the integrated result against each epic criterion, reusing valid evidence. Record gaps, agreed deferrals and declined checks accurately. Keep the epic if work or requested follow-ups remain unresolved or the operator has not accepted the overall result. Acceptance and closure can be requested together.

Before removal, verify that each agreed deferred code improvement is recorded in [docs/todo.md](../../../docs/todo.md), including those raised during final review. Add missing entries and keep the epic if recording fails. Report verification gaps and declined checks separately.

Verify the named epic is a real direct child of this checkout's `agent-out/epics/`. Check the path and its parents for symlinks and the contents for tracked or unrelated files. Stop on any mismatch. Remove only that epic on explicit closure, verify removal and report the outcome and any gaps.
