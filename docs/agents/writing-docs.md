# Writing Starlight documentation

## Where pages belong

| Location | Content |
| --- | --- |
| `docs/public/architecture/` | Engine architecture and code behavior. These pages also serve as the source for the public PDF. |
| `docs/public/` | Other publishable material, such as user guides and tutorials. Use `docs/public/README.md` to list the published pages in reading order. |
| `docs/agents/` | Agent instructions, implementation rules, and runbooks. |
| `docs/build.md` | Shared build, test, and sandbox instructions. |
| `docs/todo.md` | Deferred work and open follow-ups agreed with the operator. |

Keep one canonical page for each topic. Extend the existing page if it answers the same reader question. Give a new page a lowercase, hyphenated filename and add it to the relevant index when it becomes part of the published guide.

## Write for a reader trying to understand the code

- Start with what the subsystem owns and where a caller enters it. Describe the path from input to outcome, then explain guarantees that affect how a caller uses it. Include ownership, thread handoffs, or failure behavior where they change the outcome.
- Document behavior implemented and reachable through normal entry points. Keep plans, intentions, proofs of concept, temporary workarounds, and unfinished work in the discussion or agreed backlog.
- State current behavior in the present tense. Use established names from the code. Give enough context to understand the page in a PDF without opening the repository. Include specific symbols or paths when they help a reader trace a claim to the implementation.
- Give each paragraph one job. Keep a sentence when it adds a fact, a decision, a reason, or a step the reader needs. Cut introductions that announce the heading, summaries that repeat the preceding text, and adjectives that make no concrete claim.
- Use numbered steps for order, bullets for independent points, and tables for lookup or comparison. Split a page when its sections answer separate questions that readers would look up independently.

## Diagrams

Add a diagram when the reader needs to see a relationship, a handoff, or an order of events. Choose the simplest diagram that answers the question.

| Question | Diagram |
| --- | --- |
| What can depend on what? | An architecture diagram with arrows from consumer to provider. |
| Who calls whom, and when? | A sequence diagram with lifelines for the participants and labels for calls, replies, or queued work. |
| How does data move or change? | A flowchart that names the inputs, the stages that transform them, and the outputs. |
| Who uses and implements an interface? | An interface diagram that shows callers, the contract, and its implementations. Label each relationship. |

- Show one question per diagram. Name nodes after the modules, types, or operations discussed on the page. Explain what arrows mean and label important boundaries. Make direction and meaning readable in grayscale.
- Put the diagram near the text it supports. Use a short caption to state what the reader should notice. Use prose for guarantees and exceptions that the diagram cannot express clearly.
- Use Mermaid for small technical diagrams. Keep the diagram source with the page. Store separate publishable figure assets under `docs/public/assets/` and use paths relative to the Markdown page. For PDF export, render diagrams from the same source to vector graphics and check labels and arrows at page size.

## When to update pages

- Update documentation and diagrams only when the operator explicitly requests it. If implementation changes make a page or diagram inaccurate, tell the operator which claim is affected and why. Record a follow-up in [docs/todo.md](../todo.md) when the operator chooses to defer it.
- When asked to update a page, verify changed claims against the implementation, its callers, and tests for the relevant behavior. Update the affected prose and diagrams together so they describe the same behavior.
- Check that names and arrow directions agree with the code and that local links resolve. Preview Markdown and diagrams after editing. When exporting the PDF, check chapter order, links, captions, and page breaks in the exported document.
