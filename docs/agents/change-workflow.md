# Starlight change workflow

Use this workflow when the operator asks to open a proposal or work from an active change workspace. Standalone research, documentation, and implementation requests follow their usual paths. Use the workspace the operator identifies. Ask which one to use if more than one fits the request.

## Workspace

Keep one disposable folder per proposal under `agent-out/changes/<name>/`. A new proposal starts with `spec.md`. Add `plan.md` when preparing the design and tasks. Put research notes in `research/` when the operator asks to save them. The folder is Git-ignored, so a handoff needs access to the same checkout or a copy of the workspace.

| File | What it records |
| --- | --- |
| `spec.md` | The outcome, scope, acceptance criteria, agreed decisions, and open questions. |
| `plan.md` | The design for review, the operator's approval when given, and ordered tasks with verification results. |
| `research/` | Findings and their sources. A finding becomes a spec decision when the operator agrees to it. |

## From proposal to close

1. **Propose.** Use [$starlight-propose](../../.agents/skills/starlight-propose/SKILL.md) to discuss the behavior, define observable acceptance criteria, and create `spec.md`. Record material questions for the operator.
2. **Explore.** Use either exploration skill as needed. Give it the proposal path for context and an explicit destination under `agent-out/` if you want a note saved. For example, ask it to save a finding to `agent-out/changes/shadows/research/filtering.md`. Use the proposal or planning skill to record agreed conclusions in the spec.
3. **Design and plan.** Use [$starlight-plan](../../.agents/skills/starlight-plan/SKILL.md) to prepare the design and task checklist. Review the proposed call flow, interface names, ownership, file changes, and tests. The operator can review the design and checklist together or settle the design first. Record explicit approval of the design and task plan before implementation.
4. **Implement and review.** Use [$starlight-implement](../../.agents/skills/starlight-implement/SKILL.md) with the workspace and the task IDs or scope to implement. Review each coherent task using the [review guide](review.md) and record checks in `plan.md`. Take material design deviations, scope changes, and breaking changes back to the operator before implementing them. Task status records progress. The operator decides whether to accept the change.
5. **Document if requested.** Use [$starlight-update-docs](../../.agents/skills/starlight-update-docs/SKILL.md) when the operator asks for permanent docs. They describe verified behavior in the code.
6. **Close.** Use [$starlight-close](../../.agents/skills/starlight-close/SKILL.md) when the operator explicitly asks to close the named workspace. Confirm acceptance, verify that requested follow-ups are settled, and remove that workspace. Record only agreed code improvements in [docs/todo.md](../todo.md). Report verification gaps in the handoff. A declined check does not block closure.

The operator can approve and request implementation together, as in “Approve the plan for `agent-out/changes/shadows/` and implement T1.” They can also accept and close in one request, as in “Accept and close `agent-out/changes/shadows/`.” Record approvals only when the operator gives them.
