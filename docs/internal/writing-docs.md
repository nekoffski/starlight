# Writing engine notes

## Give each page one topic

Engine notes cover behavior implemented by the engine. Sandbox and editor
documentation are outside this scope. Use application code or demo callers to
verify an engine behavior when needed.

Name the subject the page owns, such as assets, scenes, or post-processing.
A page can be long and answer several questions about that subject. Use
descriptive headings and link to their anchors when readers need one part.
Split a page when it starts explaining another topic in its own right.

Explain a relationship where it is used. A scene can hold a model reference.
The model page explains the model's structure. The render-request page owns
the explanation of how the builder turns a model instance into draws.
Link to those pages where a reader needs the surrounding context.

## Explain details that help someone work on the engine

Start with what the topic is responsible for. Explain the flow, ownership,
ordering, and meaningful failure cases. Include an exact name, value, or
layout when it matters to an interface, diagnosis, or review. Link to code
for routine steps, signatures, and field inventories. Give facts one home
and link there from related notes.

Ground each explanation in the current implementation and its real callers.
Link to relevant tests when they show the behavior. Distinguish evidence
found in tests from checks actually run for the change. Use descriptive
language for mechanisms. The [engine boundaries](engine-contracts.md) guide
owns dependency rules and caller guarantees.

## Use plain technical language

Use the terms the engine and its callers already use. Give each term one
meaning and define unfamiliar terms where the reader first needs them.
Prefer a direct verb and a short sentence when they convey the same meaning.
Keep technical detail that helps the reader understand, act, or verify a claim.
Cut sentences that repeat nearby text or add no information.

## Keep the notes usable

Update the affected pages in the implementation phase that changes the behavior
they describe. Follow related links when checking for stale claims. Record
implemented behavior in the notes and keep proposed changes in the working
discussion. Use the [engine index](engine/README.md) as bookmarks. Add a link
to a heading when it is a better starting point than the top of the page.
