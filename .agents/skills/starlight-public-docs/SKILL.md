---
name: starlight-public-docs
description: Audit or update starlight-docs, Starlight's public engine architecture book. Use for an explicit public documentation request or a separate documentation handoff after implementation.
---

# Update public documentation

1. Start with an audit of the caller's scope within the
   [public documentation scope](../../../docs/internal/public-docs.md#scope).
   For an implementation handoff, use the changed engine behavior to find the
   affected topics. Audit the entire book against the code when the caller
   requests a full audit. Check local links across the public tree in either case.
2. Check claims and figures against the current source, callers, and tests.
   Use the [engine notes](../../../docs/internal/engine/README.md)
   to navigate. Record stale text, missing explanations, and claims that need
   runtime verification. An audit-only request ends with the findings.
3. Update the pages that own those topics. Follow the
   [documentation workflow](../../../docs/internal/workflow.md#documentation).
   Explain engine behavior with figures, TeX equations, or short code excerpts
   where they help. Follow the [equation guidance](../../../docs/internal/public-docs.md#use-equations-where-they-explain-behavior).
   Render and inspect the PDF with the project's document build when available.
4. Report what you checked and changed, along with open questions and checks
   that could not run. A completed audit can find that the existing pages are
   current.
