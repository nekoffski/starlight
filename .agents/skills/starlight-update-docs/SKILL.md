---
name: starlight-update-docs
description: Update Starlight technical Markdown and diagrams when the operator explicitly asks to document current code after exploration, discussion, or implementation.
---

# Starlight update docs

1. Read the [documentation guide](../../../docs/agents/writing-docs.md). Use the discussion, exploration, or implementation changes to identify the topic. If the operator supplies a proposal workspace, use its spec and plan to locate the affected code. Verify the behavior against current code, normal callers, and relevant tests.
2. Update the canonical Markdown page and any affected diagram sources. For a new public page, add it to the reading order in `docs/public/README.md`. Describe verified behavior available through normal entry points. Keep plans, prototypes, temporary workarounds, and incomplete work in the discussion.
3. Check changed links and diagram labels against the code. Report the pages updated and any claims you could not verify.
