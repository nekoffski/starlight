---
name: starlight-propose
description: Open or revise a Starlight change proposal through operator Q&A, with a clear scope and observable acceptance criteria.
---

# Starlight propose

Follow the [change workflow](../../../docs/agents/change-workflow.md). For a new proposal, choose a short name and create `agent-out/changes/<name>/spec.md`. For a revision, use the workspace the operator identifies.

1. Read the relevant code and guides. Ask concise questions where the answers change the intended behavior, scope, or acceptance. Distinguish assumptions and open decisions from what the operator agrees to.
2. Write or revise the spec with the outcome, scope, observable acceptance criteria, agreed decisions, and open questions. State any proposed breaking changes so the operator can decide. Keep evidence that affects a decision with that decision.
3. Give the operator the workspace path and the questions that remain. If a revision changes an approved scope or the basis of an approved design, mark the affected plan approval as pending again.
