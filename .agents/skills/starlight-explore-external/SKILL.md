---
name: starlight-explore-external
description: Research a technical topic for Starlight using original papers, specifications, production engine source, and recent work. Use for algorithms, phenomena, implementation patterns, and technical trade-offs.
---

# Starlight external exploration

Start from the operator's question. If the operator supplies a proposal workspace, read its `spec.md` for context. For a supplied or linked epic, read `epic.md` and the relevant entries in `roadmap.md`. Identify what needs explaining or deciding, then follow the evidence from the foundations to current practice.

1. **Foundations.** Find the original papers, specifications, or other authoritative explanations. Read the relevant sections in full. Explain the mechanism, assumptions, and limitations in your own words. For an algorithm, identify its inputs, main steps, and what the output represents.
2. **Implementations.** When code is relevant, inspect maintained engines or reference implementations. Trace an actual call path and its tests where available. Cite the source file and revision. Explain how each project applies the method, including constraints or trade-offs visible in its implementation.
3. **Recent work.** Look for newer papers, engine changes, and first-party announcements that materially affect the topic. Give dates or versions where they matter. Distinguish proposed techniques, measured results, and shipped behavior. For performance claims, check the workload, hardware, and comparison baseline.
4. **Synthesis.** Explain where the sources agree, where methods or conditions differ, and what remains uncertain. If the question is an engine decision, relate the options to Starlight's actual constraints and identify what would still need to be tested locally.

Lead with the answer, cite primary sources next to the claims they support, and distinguish verified findings from your own conclusions. Return the research in the conversation unless the operator supplies an output path under `agent-out/`.
