# Starlight change workflow

Use this workflow when the operator asks to open a proposal, work from an active change workspace, or coordinate changes in an epic. A change can have its own workspace without belonging to an epic. Use the workspace the operator identifies. Ask which one to use if more than one fits the request.

For direct coding requests outside this workflow, follow the [implementation guide](implementation.md) with or without [$starlight-code](../../.agents/skills/starlight-code/SKILL.md). No proposal is required. Work on an active change retains its approval requirements, including fixes from a change review.

## Selected review findings

Keep the original finding numbers across actions. Apply only the actions the operator assigns. If both specialist audits are requested together, group findings by specialty and number them continuously so a selection identifies one item.

- **Fix now**. Recheck the selected findings against the current code. Use [$starlight-code](../../.agents/skills/starlight-code/SKILL.md) for standalone work or [$starlight-implement](../../.agents/skills/starlight-implement/SKILL.md) for approved tasks in an active change. Verify the fixes and report results and gaps by item.
- **Add TODO**. Use [$starlight-add-todo](../../.agents/skills/starlight-add-todo/SKILL.md) for agreed deferred code improvements.
- **Start a change**. Use [$starlight-change](../../.agents/skills/starlight-change/SKILL.md) to carry the selected findings and their evidence into the [proposal](#from-proposal-to-close). Stop after `spec.md` unless the operator also requests planning.

## Workspace

Keep one disposable folder per proposal under `agent-out/changes/<name>/`. A new proposal starts with `spec.md`. Add `plan.md` when preparing the design and tasks. Put research notes in `research/` when the operator asks to save them. The folder is Git-ignored, so a handoff needs access to the same checkout or a copy of the workspace.

| File | What it records |
| --- | --- |
| `spec.md` | The outcome, scope, acceptance criteria, agreed decisions, and open questions. |
| `plan.md` | The design for review, the operator's approval when given, and ordered tasks with verification results. |
| `research/` | Findings and their sources. A finding becomes a spec decision when the operator agrees to it. |

## From proposal to close

Use [$starlight-change](../../.agents/skills/starlight-change/SKILL.md) for proposal, design, planning, revision, status and closure. When requirements are clear, prepare the spec, design and task checklist together. Pause for material decisions or at the stage the operator requests. For example, “Propose shadows only” ends with `spec.md` and “Plan shadows” continues through `plan.md`.

To resume, read the spec, any plan and the linked epic if present. A status request leaves the workspace untouched. Report what is decided, what is verified and what comes next. When revising, preserve unaffected task IDs and progress. Mark affected approvals pending if the scope, design or task plan changes materially.

1. **Propose.** Discuss the behavior, define observable acceptance criteria, and create `spec.md`. Record material questions for the operator.
2. **Explore.** Use either exploration skill as needed. Give it the proposal path for context and an explicit destination under `agent-out/` if you want a note saved. For example, ask it to save a finding to `agent-out/changes/shadows/research/filtering.md`. Use `$starlight-change` to record agreed conclusions in the spec.
3. **Design and plan.** Prepare the design and task checklist. Review the proposed call flow, interface names, ownership, file changes, and tests. The operator can review the design and checklist together or settle the design first. Record explicit approval of the design and task plan before implementation.
4. **Implement and review.** Use [$starlight-implement](../../.agents/skills/starlight-implement/SKILL.md) with the workspace and the task IDs or scope to implement. Follow the [implementation guide](implementation.md) for each task. Record findings and checks in `plan.md`. Use the [review guide](review.md) for a requested independent review. Take material design deviations, scope changes, and breaking changes back to the operator before implementing them. Task status records progress. The operator decides whether to accept the change.
5. **Document if requested.** Use [$starlight-update-docs](../../.agents/skills/starlight-update-docs/SKILL.md) when the operator asks for permanent docs. They describe verified behavior in the code.
6. **Close.** Use `$starlight-change` to close a named workspace only when the operator explicitly requests closure. Confirm acceptance, verify that requested follow-ups are settled, and remove that workspace. Use [$starlight-add-todo](../../.agents/skills/starlight-add-todo/SKILL.md) for agreed code improvements deferred to [docs/todo.md](../todo.md). Report verification gaps in the handoff. A declined check does not block closure.

The operator can approve and request implementation together, as in “Approve the plan for `agent-out/changes/shadows/` and implement T1.” They can also accept and close in one request, as in “Accept and close `agent-out/changes/shadows/`.” Record approvals only when the operator gives them.

## Epics

Use [$starlight-epic](../../.agents/skills/starlight-epic/SKILL.md) when the operator wants several changes to share an outcome. Keep the epic in `agent-out/epics/<name>/` in the same checkout. Both kinds of workspace are disposable and Git-ignored.

- `epic.md` records the intended result, scope, non-goals, shared constraints, overall acceptance criteria, agreed decisions and open questions. Keep shared findings in `research/` and reference material in `references/` as needed.
- `roadmap.md` records stable change IDs, observable outcomes, dependencies, status and handoffs. Keep future entries brief. Design each change when it starts.

For example, the operator could ask `$starlight-change Start C2 from the volumetric-fog epic` after accepting C1.

| ID | Outcome | Depends on | Status | Workspace or result |
| --- | --- | --- | --- | --- |
| C1 | Distant objects fade into uniform fog | None | Accepted | Verified in the courtyard view |
| C2 | Sunlight forms shafts through openings | C1 | Active | `agent-out/changes/fog-scattering/` |
| C3 | Shafts stay stable as the camera moves | C2 | Pending | |

Record the operator's agreement on direction and sequencing separately from change approvals. Start a pending entry once its dependencies are accepted. Use the [ordinary change cycle](#from-proposal-to-close) for each entry, including explicit approval of its own design and tasks. A roadmap decision never authorizes implementation. When shared decisions or constraints change, check all active plans. Record the reason and mark invalidated approvals pending in each affected `plan.md`. Preserve unaffected approvals and require renewed approval before resuming affected tasks.

At proposal time, put the epic path and entry ID together in the change's `spec.md`, for example `Epic: agent-out/epics/volumetric-fog/ C2`. Mark the entry active and record the change workspace path in the roadmap. Check both ends of the link before updating either workspace. Resolve missing or conflicting links before proceeding, following the [epic handoff](#epic-handoff) rules for interrupted closures. Keep task status and verification in the change's `plan.md`.

### Epic handoff

Before removing an accepted change, copy the epic path, entry ID and exact change workspace path from the verified link into the saved result. Record the outcome, relevant decisions, verification results and gaps under its roadmap ID. Preserve any evidence needed later in the epic workspace and verify it remains accessible independently of the change folder. Put agreed decisions affecting other changes in `epic.md`. Mark the entry accepted and keep its workspace path alongside the verified result until removal succeeds. After verifying removal, clear only the path.

If closure was interrupted, check the retained path in this checkout before retrying.

- If the folder exists, keep the epic open. Only an explicit request to close that named change authorizes retrying removal. Repeat the normal closure checks and update the existing result in place.
- If the folder is confirmed absent, a request to close the named epic or retry the named change permits clearing only the retained path. Require a unique accepted entry with a saved outcome and verification record whose epic path, entry ID and change path match the roadmap and the requested target. Preserve the result. A named change retry ends here.
- If the path is inaccessible, the evidence is incomplete or the links conflict, leave the entry untouched, report the discrepancy and keep the epic open.

Use the results to reconsider pending work. For example, inspect the moving camera view after C2 before deciding how to address C3. When the roadmap is complete, assess the combined result against `epic.md`. The operator accepts and closes the epic separately through `$starlight-epic`. Closing the last change leaves the epic available for that review. Before deleting the epic, verify that [docs/todo.md](../todo.md) contains any agreed deferred code improvements, including those from final integration review. Report verification gaps and declined checks in the handoff and exclude them from the backlog.
