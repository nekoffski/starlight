---
name: starlight-improve-codestyle
description: Audit a requested Starlight scope for logical grouping, blank lines, naming, and C++23 usage against the repository's C++ conventions.
---

# Improve Starlight code style

Accept a function, class, file, folder, module, or other named scope. Resolve it from the request and repository. Ask if it is missing or ambiguous. Follow [AGENTS.md](../../../AGENTS.md). Start read-only, without a change workspace.

## 1. Check conventions and report findings

Read the [C++ style guide](../../../docs/agents/cpp.md). Include only improvements that preserve behavior, responsibilities, ownership, and dependency direction. If the underlying issue requires redesign, leave it to [starlight-improve-architecture](../starlight-improve-architecture/SKILL.md).

- Locate the relevant declarations and definitions. Compare with nearby code to establish subsystem conventions. Restrict findings to the requested scope.
- Review [logical grouping and blank lines](../../../docs/agents/cpp.md#formatting-and-files) by hand.
- Within functions and methods, keep statements that serve one purpose together and separate distinct steps with a single blank line. Flag missing breaks that hide a transition and unnecessary breaks that split a coherent step.
- In headers and between method definitions, check whether blank lines make related declarations, members, and operations easy to scan. Use nearby conventions and explain which groups a spacing change would clarify.
- Apply the [naming guide](../../../docs/agents/naming.md) to types, methods, files, and other identifiers. For each type in scope, compare its name with what callers use it for. Flag names that obscure what the type does, what it acts on, or what information it carries.
- For each proposed rename, show the current and suggested names alongside related methods and variables at a representative call site. Explain which domain distinction or effect becomes clearer.
- Review comments, include hygiene, expressions, control flow, and helper and factory conventions. Check [types and interfaces](../../../docs/agents/cpp.md#types-and-interfaces), const usage, local resource handling, filesystem APIs, and [error handling](../../../docs/agents/cpp.md#errors-and-state-changes) against the existing contract. Apply test conventions where relevant.
- Respect documented exceptions. Group repeated instances of the same rule with representative locations and a count where known. Flag any rename that would break callers before offering a direct fix.

Return a prioritized, numbered list in chat. For each item, distinguish a rule violation from a suggested improvement. Cite the file and symbol or line, link the relevant guideline, and explain the impact, smallest useful fix, and likely extent of the work. State coverage and gaps. If nothing qualifies, say so and stop.

## 2. Act on the operator's choices

Ask the operator to assign actions by item number and wait. Leave unselected items alone.

- **Fix now** — Apply the selected fixes directly, preserving unrelated edits. Resolve any breaking or scope-changing decisions with the operator first. Run the relevant [checks](../../../docs/build.md) and report results and gaps.
- **Add TODO** — Use [starlight-add-todo](../starlight-add-todo/SKILL.md) for the agreed deferred work.
- **Start a change** — Use [starlight-propose](../starlight-propose/SKILL.md) for the selected work. Carry the findings into the proposal and leave implementation for later.
