# Codebase TODOs

- [ ] **Review code smells and unify coding style.** Walk the engine and its
  tests module by module. Flag concrete maintainability issues such as duplicated
  logic, unclear ownership, and complex control flow. Compare naming, error
  handling, and formatting with [AGENTS.md](../AGENTS.md) and
  [`.clang-format`](../.clang-format). Group fixes into small, reviewable
  changes and keep mechanical cleanup separate from behavior changes.

- [ ] **Clarify names that hide their role.** Review types, functions, and
  fields across the engine for names that make their purpose or place in the
  data flow hard to infer. Pick terms that say what the code represents or
  produces, and use them consistently across callers, tests, and docs. Start
  with the renderer's `RenderItem`, `PrimitiveDraw`, and `DrawBatch` vocabulary.
