---
name: starlight-implement
description: Plan and implement a Starlight feature or behavior change as a milestone with reviewable phases. Use when asked to add a capability or change engine behavior.
---

# Implement a Starlight milestone

1. Read the [agent workflow](../../../docs/internal/workflow.md#agree-on-a-milestone)
   and the relevant [engine boundaries](../../../docs/internal/engine-contracts.md).
   Start with the requested outcome. Trace the existing caller and tests before
   proposing a design.
2. Agree on the milestone and phase plan. Give each phase a coherent deliverable,
   the behavior it preserves, and a way to verify it. Use the workflow's diff size
   target and ask the operator about exceptions that would keep a change coherent.
3. Discuss and implement the current phase. Apply the
   [C++ style guide](../../../docs/internal/coding-style.md). Update affected
   [engine notes](../../../docs/internal/engine/README.md) with the code when an
   implementation path changes.
4. Run relevant checks and prepare the
   [phase review](../../../docs/internal/workflow.md#deliver-and-review-one-phase).
   Give the operator a reading order, the decisions to review, and verification.
   If a maintainer review was requested, pass it the phase scope, diff range,
   and checks. Wait for the operator before starting the next phase.

If a public docs pass was requested, hand off engine changes relevant to
`starlight-docs` and their evidence to `starlight-public-docs` after the final
phase.
