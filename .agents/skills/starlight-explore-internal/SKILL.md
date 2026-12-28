---
name: starlight-explore-internal
description: Explore a Starlight module, class, code flow, or the whole engine and summarize its behavior, docs, tests, maintainability, and improvement opportunities.
---

# Starlight internal exploration

Keep the code and docs investigation read-only and within the requested scope. If the operator supplies a proposal workspace, read its `spec.md` for context. For a supplied or linked epic, read `epic.md` and the relevant entries in `roadmap.md`. Start at the normal entry points and trace relevant callers, dependencies, and ownership. Read the matching docs, test cases and registration, and the relevant guides in [AGENTS.md](../../../AGENTS.md). For a broad scope, map the modules first and say which paths you examined in detail.

Return a short report with five parts.

1. **Behavior.** Explain the purpose, main flow, interfaces, and ownership.
2. **Documentation.** Identify what is documented, stale, or missing. Check claims against the implementation.
3. **Tests.** Identify test targets, behavior covered, and gaps. State whether you ran any tests and what they showed.
4. **Maintainability.** Assess naming, responsibilities, coupling, and compliance with the relevant Starlight rules.
5. **Improvements.** Prioritize concrete opportunities in the code, architecture, or docs. Explain the impact and propose a scoped next step for each.

Point to the relevant files or symbols and distinguish verified findings from assumptions. Return the report in the conversation unless the operator supplies an output path under `agent-out/`.
