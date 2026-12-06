# Starlight public documentation

## Scope

`starlight-docs` is the single public book. It explains the architecture of
the implemented engine, including module responsibilities, data flow, and
resource lifetimes. Use short excerpts or links to engine code when they help
explain a contract or trace a call.

Sandbox and editor documentation are outside the current scope. Demo code can
serve as evidence for engine behavior. Keep the existing quick-start role of the
root README for building and running demos.

## Order the chapters

Organize chapters by what the reader needs to understand first. Introduce
concepts before using them to explain later behavior. Each chapter owns one
topic and uses subheadings for the questions that belong to it. Follow the
[writing guide](writing-docs.md) for language and terminology.

Use the [engine notes](engine/README.md) to trace a topic, then verify the
chapter against the implementation. A reader can follow a link to a detailed
note when it adds useful context. Define the terms needed for the chapter in
the chapter itself.

## Choose figures by what they explain

When drafting or auditing a chapter, look for relationships readers would
otherwise have to reconstruct from prose. Prefer diagrams for thread handoffs,
resource state changes, decision branches, and render pass dependencies.
Add a figure where it helps the reader trace behavior or diagnose a failure.

Identify the question a figure should answer before drawing it. Use a UML
sequence diagram for messages or lifetimes across participants. Use an activity
diagram for a decision with meaningful branches. Use a class or component
diagram when relationships are the subject. A table or a short example may
answer the question on its own.

Use the notation consistently. Sequence diagrams show participants, lifelines,
and correctly directed calls or returns. Label the actual messages and use
guards for conditional paths. Caption the figure with the behavior it explains.
Keep editable SVG figures or PNG captures in [figures](../public/figures).
Review the printed size of labels and line weights.

## Use equations where they explain behavior

Use an equation when it clarifies a calculation readers need to follow,
such as a projection, filter, or color transform. Put display equations in
fenced `math` blocks containing TeX. Define the symbols, coordinate spaces,
and units that matter. Match the implemented operation order, constants,
and edge cases. Link to the code that implements the equation.

````markdown
```math
f(x) = \frac{x}{1 + x}
```
````

Check the typeset equation in the PDF at normal reading size. Use a short
example when it helps the reader see what the calculation changes.

## Build and review the PDF

Use numbered Markdown chapters under [architecture](../public/architecture).
Keep one level-one heading per chapter and use level-two or level-three headings
for its sections. Use the print stylesheet for page size, typography, figures,
and page numbers. Use the chapter headings for the linked contents page.

The single-book build must publish `docs/starlight-docs.pdf` from the
architecture chapters. Keep the existing build entry point, which uses Node.js
22.12 or later and Google Chrome. Run it from the repository root:

```sh
npm install --prefix docs/public --no-package-lock
npm run --prefix docs/public pdf
```

Set `STARLIGHT_CHROME` to the browser executable if Chrome is installed at a
different path. Use a temporary browser profile for local sources.

Render every PDF page for visual review. With Poppler, run:

```sh
review_dir="$(mktemp -d)"
pdftoppm -r 144 -png docs/starlight-docs.pdf "$review_dir/starlight-docs"
```

Check chapter order, PDF bookmarks, links, code wrapping, and equation layout.
Check figure legibility and whether each caption stays with its figure. Verify
that every page has the expected content and is ready to read at normal zoom.
