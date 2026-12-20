# Working on Starlight

Starlight is a C++23 game engine with a rendering sandbox and an optional Qt editor.

## Guides

- Before working on the editor, read and follow the [editor visual guidelines](docs/agents/editor-visuals.md). Check every visible change against the verification list.
- Read the [C++ style guide](docs/agents/cpp.md) before writing or reviewing C++.
- Read the [naming guide](docs/agents/naming.md) before choosing, changing, or reviewing code and file names.
- Read the [build system guide](docs/agents/build-system.md) before changing CMake or build configuration.
- Read the [design and maintainability guide](docs/agents/design-guidelines.md) before adding or changing a type, interface, ownership relationship, or dependency.
- Read the [engine invariants](docs/agents/engine-invariants.md) before changing engine behavior, tests, build dependencies, or module boundaries.
- Use the [change workflow](docs/agents/change-workflow.md) when the operator requests a proposal or selects an active change workspace.
- Use the [review guide](docs/agents/review.md) when reviewing implementation changes.
- Select checks according to the [verification scope](docs/agents/review.md#verification-scope). Use incremental builds and focused tests during implementation.
- Update documentation only when the operator explicitly requests it. Follow the [documentation guide](docs/agents/writing-docs.md) for technical docs and diagrams.
- Use the [build and test guide](docs/build.md) for setup, builds, tests, and sandbox runs.

## Working with the operator

- Use independent judgment. If the code, tests, or project constraints give you reason to disagree with the operator, say so plainly, explain the evidence, and suggest a better approach. Revise your view when new evidence warrants it.
- Keep changes within the agreed scope and preserve unrelated edits. Make routine decisions yourself. Bring breaking changes and decisions that change the scope or design intent to the operator before acting on them.
- Distinguish what you verified from what you inferred. Report the checks you ran, their results, and any important gaps.
- Use approved Computer Use access to Starlight Editor (`com.nekoffski.starlight.editor.dev`) when the changed functionality needs interactive or visual verification. Use disposable projects and the rebuilt editor. Keep automated tests, GPU readbacks, and sandbox logs for deterministic checks. If editor access is unavailable, report the gap without requesting broader computer or screen access.
- Reserve `docs/todo.md` for concrete code improvements the operator agrees to defer. Do not add manual checks, test runs, or verification gaps to the backlog. Do not repeat a check the operator declines or treat it as a condition for closure.

## Workspace

Keep disposable work in `agent-out/`, including scratch notes, research drafts, proposal workspaces, and temporary outputs.

## Commits

- Use `<type>: <imperative summary>` with a lowercase type and a short, specific subject. For example, `refactor: attach shared draw lists directly to passes`.
- Use `feat` for a feature, `fix` for a behavior correction, `refactor` for an implementation change that preserves behavior, and `docs` for documentation and agent guidance. Add a short body when the reviewer needs the reason or context to understand the change.

## Skills

Name repository skills with the `starlight-` prefix. Update this list when adding, renaming, or removing a skill.

- [starlight-add-todo](.agents/skills/starlight-add-todo/SKILL.md) records or updates an agreed code improvement in `docs/todo.md`.
- [starlight-close](.agents/skills/starlight-close/SKILL.md) closes an accepted change and removes its disposable workspace.
- [starlight-explore-external](.agents/skills/starlight-explore-external/SKILL.md) researches technical topics through foundational sources, production implementations, and recent work.
- [starlight-explore-internal](.agents/skills/starlight-explore-internal/SKILL.md) investigates a code scope and reports on behavior, docs, tests, maintainability, and improvements.
- [starlight-implement](.agents/skills/starlight-implement/SKILL.md) implements and reviews tasks from an approved change plan.
- [starlight-improve-architecture](.agents/skills/starlight-improve-architecture/SKILL.md) challenges domain responsibilities, dependency direction, and class and interface design in a chosen scope.
- [starlight-improve-codestyle](.agents/skills/starlight-improve-codestyle/SKILL.md) checks logical grouping, blank lines, naming, and C++ usage in a chosen scope while preserving the design.
- [starlight-plan](.agents/skills/starlight-plan/SKILL.md) prepares a reviewable design and task checklist for a proposal.
- [starlight-propose](.agents/skills/starlight-propose/SKILL.md) defines a change's scope and acceptance criteria with the operator.
- [starlight-retro](.agents/skills/starlight-retro/SKILL.md) reviews finished Codex sessions for outcomes, guideline adherence, and agent harness improvements.
- [starlight-update-docs](.agents/skills/starlight-update-docs/SKILL.md) updates technical Markdown and diagrams when the operator asks.
