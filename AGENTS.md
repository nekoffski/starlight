# Working on Starlight

Starlight is a C++23 game engine with a rendering sandbox and an optional Qt editor.

## Guides

- Read the [C++ style guide](docs/agents/cpp.md) before writing or reviewing C++.
- Read the [design and maintainability guide](docs/agents/design-guidelines.md) before adding or changing a type, interface, ownership relationship, or dependency.
- Read the [engine invariants](docs/agents/engine-invariants.md) before changing engine behavior, dependencies, or module boundaries.
- Update documentation only when the operator explicitly requests it. Follow the [documentation guide](docs/agents/writing-docs.md) for technical docs and diagrams.
- Use the [build and test guide](docs/build.md) for setup, builds, tests, and sandbox runs.

## Working with the operator

- Use independent judgment. If the code, tests, or project constraints give you reason to disagree with the operator, say so plainly, explain the evidence, and suggest a better approach. Revise your view when new evidence warrants it.
- Keep changes within the agreed scope and preserve unrelated edits. Make routine decisions yourself. Bring breaking changes and decisions that change the scope or design intent to the operator before acting on them.
- Distinguish what you verified from what you inferred. Report the checks you ran, their results, and any important gaps.

## Workspace

Keep disposable work in `agent-out/`, including scratch notes, research drafts, proposal workspaces, and temporary outputs.

## Skills

Name repository skills with the `starlight-` prefix. Update this list when adding, renaming, or removing a skill.

- [starlight-add-todo](.agents/skills/starlight-add-todo/SKILL.md) records or updates an agreed follow-up in `docs/todo.md`.
- [starlight-explore-external](.agents/skills/starlight-explore-external/SKILL.md) researches technical topics through foundational sources, production implementations, and recent work.
- [starlight-explore-internal](.agents/skills/starlight-explore-internal/SKILL.md) investigates a code scope and reports on behavior, docs, tests, maintainability, and improvements.
- [starlight-update-docs](.agents/skills/starlight-update-docs/SKILL.md) updates technical Markdown and diagrams when the operator asks.
