# Agent workflow

## Agree on a milestone

Start with the operator's expected outcome and scope. Read the relevant callers,
tests, [engine boundaries](engine-contracts.md), and [engine notes](engine/README.md).
Propose phases with a reviewable deliverable, verification, and the behavior each
phase preserves.
Agree on the milestone and phase plan before editing. Keep working plans under
the ignored `agent-out/` directory.

Aim for about 400–500 changed lines of code, including tests, or fewer per phase.
Count additions and deletions. Treat that as a review target. If splitting the
work would leave broken intermediate code, require repeated refactoring in
later phases, or make the change harder to review, ask the operator to agree on
a larger coherent phase. Explain what belongs together and why.

## Deliver and review one phase

1. Start each phase by discussing what the operator dislikes about the current
   behavior and what this phase should deliver. Resolve anything that changes
   the scope before editing.
2. Read the affected code and callers. Reuse existing code where it fits, preserve
   unrelated working-tree edits, and follow the [C++ style guide](coding-style.md).
   Apply the [coupling rules](coding-style.md#reduce-coupling-across-the-whole-path)
   to an actual call path before changing a design.
   If the scoped approach requires breaking a contract or adding a workaround
   that introduces a code smell, stop and agree on an approach with the operator.
   Record concrete deferred improvements in [TODOs](../todos/README.md).
3. Register new compiled sources and tests in CMake. Add or update focused tests
   for behavior changes. Find available test targets and backend conditions in
   [the engine test registration](../../src/engine/tests/CMakeLists.txt).
   Use the [build and test commands](../../README.md).
   After a Debug build, use `ctest --preset conan-debug --output-on-failure -R '<pattern>'`
   to rerun focused cases. Verify GPU-visible changes on the applicable backend
   when available.
4. Update affected [engine notes](engine/README.md) in the same phase when the
   change alters a described implementation path. Follow the
   [engine note writing guide](writing-docs.md) and verify the notes against the
   changed code and tests.
5. Report what passed, what was untested, and any blockers. Tell the operator
   where to start reading the diff and what behavior or tradeoff to review.
   For a design change, show one changed call site and identify where the
   remaining decision is enforced.
   Stop for review and wait for the operator before starting the next phase.

## Reassess failing tests after a refactor

Tests verify intended behavior. An existing assertion alone does not establish
a production contract. When a test fails, identify the guarantee it protects
and check it against the requirements, documented guarantees, or actual callers.
Fix production code when it breaks that guarantee. If the guarantee still
matters but the test relied on an old implementation detail, rewrite the test
to exercise the supported call path. Remove a test whose only expectation is
obsolete. Never add production behavior solely to make a test pass.

## Skills

- [`starlight-implement`](../../.agents/skills/starlight-implement/SKILL.md) plans
  and delivers a milestone in phases.
- [`starlight-refactor`](../../.agents/skills/starlight-refactor/SKILL.md) proposes
  a refactor for agreement, then carries it out in phases.
- [`starlight-public-docs`](../../.agents/skills/starlight-public-docs/SKILL.md)
  audits the requested public documentation scope before making changes.

## Maintainer review

Ask Codex to use [`starlight-maintainer`](../../.codex/agents/starlight-maintainer.toml)
when the operator requests a code review or the agreed phase plan includes one.
Give it the diff or base revision, the intended behavior, and the checks already
run. The maintainer reports findings on design fit, correctness, and maintenance
cost for the operator's phase review.

## Commit subjects

When making a commit, use `type: imperative summary`. Use a lowercase prefix,
one space after the colon, and a verb that says what the commit does.

| Prefix | Use for | Example |
| --- | --- | --- |
| `feat:` | A new capability | `feat: add exposure controls to the sandbox` |
| `fix:` | A behavior correction | `fix: retain textures through accepted frames` |
| `refactor:` | An internal change that preserves behavior | `refactor: isolate frame plan validation` |
| `docs:` | Documentation changes | `docs: explain shader compilation` |
| `test:` | Changes primarily to tests | `test: cover window closure during dispatch` |

Choose the prefix by the commit's main purpose. Verify the subject before
committing and verify the recorded subject with `git log -1 --format=%s`.

## Documentation

Update internal rules in the phase that changes the workflow. Keep agent rules
and engine notes in `docs/internal/`. The notes describe implemented engine
behavior and can supply evidence for `starlight-docs`.

Review public docs in a separate, explicitly invoked pass. The operator can
choose topics within the [public documentation scope](public-docs.md#scope) or
ask for a full audit. Start by checking existing claims and figures against the
current code, callers, and tests. Check links across the public tree and report
the scope verified. A code phase can hand off relevant engine changes and the
evidence gathered during verification.

Follow the [public documentation guide](public-docs.md) for the Markdown and
figure sources, chapter order, PDF generation, and visual review.

Keep public pages free of agent runbooks and TODOs. Cite the implementation and
tests directly in internal contracts so the two sets of docs can evolve
independently. Keep proposals in the milestone discussion and deferred work in
[TODOs](../todos/README.md). Do not create ADRs.
