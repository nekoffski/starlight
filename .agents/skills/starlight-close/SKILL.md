---
name: starlight-close
description: Close an accepted Starlight change when the operator explicitly names its workspace for removal.
---

# Starlight close

Follow the [change workflow](../../../docs/agents/change-workflow.md). An explicit request to accept and close a named workspace counts as both decisions.

1. Resolve the named workspace in the current checkout. It must be a real, direct child of `agent-out/changes/` inside the repository. Check the target and its parent directories for symlinks. Check for tracked or unrelated files before removing anything.
2. Read `spec.md` and `plan.md`. Confirm the operator accepted the implementation and every acceptance item has a result or an agreed deferral. Confirm that documentation or other follow-ups requested before closure are done. If anything is unresolved, report it and keep the workspace for review.
3. Record any agreed deferrals in [docs/todo.md](../../../docs/todo.md) using the [TODO skill](../starlight-add-todo/SKILL.md). Remove only the named workspace folder after these checks and verify that it is gone. Report the closure and any recorded deferrals.
