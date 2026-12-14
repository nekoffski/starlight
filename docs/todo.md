# TODO

Record concrete code improvements the operator agrees to defer. Keep manual checks and test runs out of this list. Record the affected paths, the issue and its impact, and a proposed next step. Update an existing entry when it already covers the same issue.

## Renderer

### High priority

- [ ] **Validate window depth before frame admission.** `FramePassValidation` can accept invalid clear depths or window depth without a single surface color target. Metal then rejects the frame during recording. Check both conditions before queueing and cover rejection through a custom `RenderPath` in `FrameGraph.test.cpp`.
- [ ] **Measure resource retirement stalls.** `Renderer::waitForFrames` drains pending frames and waits for GPU idle on resource release, which can stall the worker during asset churn. Benchmark repeated texture, shader and primitive releases with frames in flight before deciding whether to defer retirement until GPU completion.

### Medium priority

- [ ] **Move render device creation into the application.** `RenderingSystem.cpp` calls `Platform::createRenderDevice`, coupling the renderer to the platform module that implements its RHI. Have `Application` create the device and transfer ownership to `RenderingSystem`.
- [ ] **Track frame outcomes.** An accepted frame can later fail recording or be skipped when its drawable changes. Logs alone make it hard to quantify these outcomes. Add counters for admissions, dropped frames, recording failures and busy-slot retries in `Renderer` and `DrawListEncoder`.

### Low priority

- [ ] **Document the renderer lifecycle.** Authors of custom render paths must piece together ownership and failure guarantees across several headers. Add a guide under `docs/public/architecture/` tracing a custom `RenderPath` from submission through GPU completion, including pass ordering, persistent resources, frame-local textures and error reporting.
- [ ] **Remove the test-only renderer command.** `RendererNoop` adds a production command and dispatcher branch solely to fill the queue in `AssetSystem.test.cpp`. Use existing commands in a test fixture to preserve queue saturation coverage, then remove the variant and handler.
