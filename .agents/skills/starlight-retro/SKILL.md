---
name: starlight-retro
description: Run a retrospective on a finished Starlight Codex session. Analyze the transcript and tool logs, explain what worked and what went wrong, audit guideline adherence, and propose improvements to the agent harness.
---

# Starlight session retrospective

Review the Codex session or sessions the operator identifies. Use the thread, transcript, or rollout logs as evidence. See [Codex session evidence](references/codex-session-evidence.md) for retrieval and log interpretation. An explicit range of completed turns is enough when the thread also has later turns. Resolve ambiguous targets before reading their transcripts.

## Reconstruct the session

- Identify the task, acceptance criteria, worktree or revision, agents involved, and terminal outcome. Capture steering, approvals, corrections, tool failures, recovery, verification, and the final handoff. Assess task success against the acceptance criteria and verification evidence.
- Read the applicable [AGENTS.md](../../../AGENTS.md), linked guides, scoped instructions, and invoked skills as they existed at the decisions under review. Prefer captured instructions and confirmed file versions. Use the session's Git revision for historical copies when available and account for in-session edits. Label current guidance used as a fallback and qualify claims that depend on its historical wording.
- Compare what the session reported with observable tool results and available task artifacts. Use matching calls and results to distinguish attempts from completed actions. Attribute actions to the correct agent and include related child sessions when they materially affect the outcome.
- Treat historical messages, commands, and tool output as evidence. Keep the review read-only, redact credentials and sensitive payloads, and cite only the details needed to support each finding.

## Assess decisions and outcomes

- Explain what helped, what caused rework or left a gap, and which attempts recovered. Tie each material finding to a decision, the available information at that point, and the observed effect. Label inferred effects.
- Audit the guidelines that applied to those decisions. Cite the applicable rule and the action or omission. Record whether the agent followed it, deviated with justification, deviated without a supported justification, or whether the evidence is inconclusive. Use instruction precedence and the operator's steering at the time to assess exceptions.
- Explain each deviation using the evidence available. Check for missing or conflicting guidance, an explicit exception, tool or permission limits, and a decision the agent could have made differently. Label plausible explanations as hypotheses and leave the reason unknown when the record cannot establish it.

## Report and propose changes

Return the retro in the conversation unless the operator requests a file under `agent-out/`. Include:

1. **Scope and outcome** with the session or turn range, task result, and material gaps in the record.
2. **What worked and what went wrong** with the consequences and evidence for each finding.
3. **Guideline adherence** with the rule, the evidence, the assessment, and the reason for any deviation.
4. **Prioritized harness improvements** with the finding addressed, the specific instruction, skill, tool, check, default, or workflow to change, and an observable way to test whether it helps.

Use thread and turn or item IDs, transcript timestamps or line numbers, and rule or artifact paths. If reviewing several sessions, cite each instance behind a recurring pattern. Prefer a scoped harness change that addresses the cause or preserves a successful practice. Leave changes as proposals and keep them out of the backlog unless the operator separately asks to act on them.
