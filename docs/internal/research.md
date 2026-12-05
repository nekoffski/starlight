# Research for Starlight changes

1. Write the question and what the answer will decide. Read Starlight's current
   call path, tests, and constraints first. Record the workload, backend, and
   compatibility assumptions that matter.
2. Find the original paper or whitepaper, official specification, or first-party
   source and tests. Use books and cookbooks to learn vocabulary and locate
   references. Follow summaries back to the evidence behind the claim.
3. Verify the part you plan to use. Record the paper section, equation, figure,
   or the upstream revision and source path. Check assumptions behind performance
   and image quality claims, such as resolution, scene, hardware, and baseline.
4. Compare the technique with the local path. For rendering, trace resource
   formats and lifetimes, passes, shader inputs, and synchronization. Check
   Metal and Vulkan constraints when relevant. Identify what a test or sandbox
   comparison would need to show.
5. Give the operator a short synthesis with links, applicability to Starlight,
   and open questions. Separate sourced results from your inference. Keep
   exploratory notes under `agent-out/`. Put a concrete deferred improvement in
   [TODOs](../todos/README.md). Public docs describe the implemented result.

For example, to evaluate a different bloom filter, trace the existing passes and
their sizes in [Bloom.cpp](../../src/engine/starlight/renderer/postprocess/Bloom.cpp).
Compare the paper's sample footprint and edge handling with
[the Metal readback test](../../src/engine/tests/renderer/MetalBloom.test.cpp).
Use the lantern demo's bloom toggle to compare the halo at the same camera pose
and exposure. Record which observations came from readback or a live run.

## Starting sources

| Question | Where to start |
| --- | --- |
| How does a rendering technique work in production? | [SIGGRAPH Advances in Real-Time Rendering](https://advances.realtimerendering.com/) for author slides, papers, and implementation constraints. |
| Where can I find a worked graphics technique? | [GPU Gems](https://www.nvidia.com/en-us/drivers/gpu-gems-home/) for cookbook chapters by their authors. Check the original API and hardware assumptions against the target. |
| What does the backend guarantee? | [Apple Metal documentation](https://developer.apple.com/documentation/metal) and the [Khronos Vulkan Registry](https://registry.khronos.org/vulkan/) for API contracts. |
| How does another engine organize the same problem? | [Godot's architecture overview](https://docs.godotengine.org/en/latest/engine_details/architecture/godot_architecture_diagram.html), its linked source, and [Filament's repository and samples](https://github.com/google/filament). Pin a revision for any source comparison. |
| Where can I get oriented in engine design? | Jason Gregory's [Game Engine Architecture](https://gameenginebook.com/) for concepts and references. Check the edition and trace details back to original sources when they affect the decision. |
