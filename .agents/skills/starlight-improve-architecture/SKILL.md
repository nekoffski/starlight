---
name: starlight-improve-architecture
description: Audit a requested Starlight scope for domain responsibilities, dependency direction, class and interface design, and opportunities to simplify and reuse code.
---

# Improve Starlight architecture

Accept a function, class, file, folder, module, or other named scope. Resolve it from the request and repository. Ask if it is missing or ambiguous. Follow [AGENTS.md](../../../AGENTS.md). Keep the audit read-only. Report in chat and leave code, change workspaces and the backlog untouched until the operator selects an action.

## 1. Challenge the design and report findings

Read the [design guidelines](../../../docs/agents/design-guidelines.md) and [engine invariants](../../../docs/agents/engine-invariants.md). Review who owns behavior, state, lifetimes, and contracts. Leave local C++ conventions, naming, and formatting to [starlight-improve-codestyle](../starlight-improve-codestyle/SKILL.md).

- Trace real calls from a consumer through the implementation. Follow wiring, data flow, and teardown as relevant. Use adjacent code as evidence and keep findings within scope.
- For each significant dependency, identify the consumer, provider, and capability used. Check [module boundaries](../../../docs/agents/engine-invariants.md#module-boundaries) and [internal dependencies](../../../docs/agents/engine-invariants.md#dependencies-inside-a-module), including indirect references and cycles. Distinguish runtime call flow from which module must know about the other's types.
- Challenge even permitted dependencies. Who owns the domain rule? Why should this consumer know this provider? Could the caller supply the needed data or a narrower contract? Check [patterns and antipatterns](../../../docs/agents/design-guidelines.md#patterns-and-antipatterns) for split invariants, unrelated responsibilities, leaked implementation details, and hidden ordering requirements.
- When reviewing a diff, account for added, changed, and removed files, including untracked files. Identify the main sources of growth in production code and tests, and trace each significant addition to a required behavior or invariant. Use line counts, new types, interfaces, code paths, and dependencies as indicators of complexity. For an existing code scope, examine its implementation footprint in the same way.
- Actively seek a smaller design. Search existing callers and adjacent implementations for code, contracts, domain owners, and test fixtures that already fulfill part of the requirement. Compare extending or reusing them with introducing new ones. Propose removing duplicated policy, repeated validation, unnecessary wrappers, redundant state, speculative generality, or test duplication where the same guarantees can be preserved. Consolidate only when the responsibilities and reasons for change align.
- For each simplification, identify what can be removed or reused, which files and callers would change, and the likely reduction in total implementation and maintenance cost. Consider the cost of new abstractions and the resulting diff across production code and tests. Preserve readability, ownership, module boundaries, supported behavior, and meaningful verification.
- Test each proposed fix against the strongest reason to keep the current design. Walk a plausible change through both designs and compare affected callers, lifetimes, and complexity. Explain the tradeoff. Drop speculative abstractions and label any challenge to a documented boundary as a design proposal.

Return a prioritized, numbered list in chat. For each item, distinguish a rule violation from a suggested improvement. Cite the file and symbol or line, link the relevant guideline, and explain the impact, smallest useful fix, and likely extent of the work. For a diff, summarize the principal contributors to its size and report concrete simplification and reuse opportunities with estimated net reductions when practical. State coverage and gaps. If nothing qualifies, say so and stop.

## 2. Act on the operator's choices

Offer **Fix now**, **Add TODO** and **Start a change** by item number and wait for the operator's choices. Follow the [selected findings workflow](../../../docs/agents/change-workflow.md#selected-review-findings) for each action. Leave unselected items alone.
