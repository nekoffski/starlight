---
name: starlight-refactor
description: Investigate a Starlight design or maintainability problem, propose a behavior-preserving refactor, and carry it out after operator agreement. Use for a targeted redesign or a scoped search for code smells.
---

# Refactor Starlight code

1. Read the [engine boundaries](../../../docs/internal/engine-contracts.md),
   [C++ style guide](../../../docs/internal/coding-style.md), and the connected
   code and callers. If the operator asks you to look for opportunities, rank
   concrete findings by the cost or risk visible in the code.
2. Describe the existing responsibility, a concrete example of the problem,
   and the proposed change. Show the resulting shape at a caller. Explain what
   gets simpler, which behavior to preserve, and how to verify it. Discuss
   changes to a boundary or caller guarantee explicitly.
3. Stop for agreement on the design and scope. Then carry out the accepted
   change using the [phase workflow](../../../docs/internal/workflow.md#deliver-and-review-one-phase).
   Ask for a separate decision if implementation exposes a need to change
   caller-visible behavior or broaden the scope.
