# Design and maintainability

## Ownership and dependencies (SOLID)

- Start with a real call path. Identify who owns the state, who decides the behavior, and what the caller needs. Keep validation and lifecycle rules with the owner so a change to the rule has one place to go.
- Search for an existing owner before adding a type or helper. Extend the existing contract when it represents the same responsibility and preserves what callers rely on. Keep responsibilities separate when they change for different reasons, even if they currently handle similar data.
- Create and wire collaborators where their lifetime is managed. Give each consumer the smallest capability it needs through an existing interface, a narrow callback, or a small new contract when justified. Keep implementation selection and shutdown at the composition point. Follow the [engine invariants](engine-invariants.md) when crossing a module boundary.
- When a contract has multiple implementations, preserve the guarantees callers depend on, including ownership, errors, and when work is complete. Keep implementation-specific choices behind that contract.

## Naming by responsibility

- Search for related names before introducing a new term. Use one term for one concept and carry it through types, functions, and tests.
- When related types have distinct roles, put that distinction in the name. A request describes intent, a plan describes prepared work, and a result describes an outcome. Use the role, stage, or guarantee that lets a caller tell which type it needs. Shared fields alone are a poor reason to give two types the same name or merge them.
- Read the name at a real call site. The type and operation names should tell the reader what is being passed, created, or changed. If two nearby types still look interchangeable at the call site, clarify their responsibilities or rename them within the affected scope.

## Design for the next change

- Before introducing an owner, dependency, or API, walk through one plausible follow-up grounded in an existing caller, a known variation, or agreed work. Check which code and tests would change. If a local change would force unrelated callers or modules to change, revisit the boundary before settling on the design.
- **KISS.** Use the simplest implementation that preserves the right ownership and dependency direction. An existing interface or a concrete collaborator can be enough. Add a layer when it takes on a clear responsibility, such as adapting between two contracts or owning a resource lifecycle.
- **YAGNI.** Build the behavior needed today and give the first implementation the owner and lifetime the feature calls for. Add extension points, switches, and alternate implementations when there is a concrete need for them.
- Before handing off a design change, inspect a representative caller and the implementation it reaches. Check that the names describe what happens, the lifetime has one clear owner, and a change to the implementation can stay within its owning module when the public contract holds.

## Changing existing behavior

- Propose the cleaner design even when it requires changing an existing contract. Before making a breaking change, explain which callers, behavior, or stored data would be affected and ask the operator to decide.
- Implement the agreed contract directly with one supported path. Keep compatibility bridges, migrations, and parallel legacy paths out of the design.

## Patterns and antipatterns

| Area | Good patterns | Antipatterns to flag |
| --- | --- | --- |
| Class | Keep state and the operations that preserve its invariants together. Use a value type for data that travels together. Use an adapter at the boundary when an external API needs translation. | A god object that manages unrelated lifetimes or acts as a route to other services. Public setters that allow callers to construct invalid intermediate states. |
| Function | Give the function one observable purpose. Keep the steps of an operation together when they protect the same invariant. Make state changes visible in the operation's name and contract. | A query that changes caller-visible state. An opaque flag that switches between unrelated operations. A helper that just forwards arguments and adds no policy or translation. |
| File | Group implementation and private helpers by responsibility. Split a file when it contains independent responsibilities that change for different reasons. Name each file for the concept it owns. | A catch-all utilities file that grows to serve unrelated modules. One responsibility scattered across files that only forward calls or re-export declarations. |
| Interface | Design around a complete caller operation. Express required inputs directly and make important ordering and lifetime rules explicit. Use a scoped object when a sequence must complete or clean up together. | A wide interface that forces callers or test doubles to supply unrelated capabilities. A shared API that exposes concrete backend types to its callers. Temporal coupling that requires callers to discover an implicit call order. |
