# Engine notes

These notes trace the current implementation. The
[engine boundaries](../engine-contracts.md) guide owns dependency rules and
caller guarantees. See [writing engine notes](../writing-docs.md) when updating
this reference.

| Question | Start here |
| --- | --- |
| Where do input queries and events get their values? | [Input](input.md) |
| Where are camera matrices calculated? | [Camera](camera.md) |
| How are entities read and edited? | [Scene](scene.md) |
| How do nodes and meshes represent a model? | [Models](models.md) |
| How are vertex data and index ranges validated? | [Geometry](geometry.md) |
| When is an asset usable, replaced, or released? | [Assets](assets.md) |
| Where does glTF data become an engine asset? | [Model import](assets.md#model-import) |
| How do scene instances and materials become draw items? | [Render requests](render-requests.md) |
| What happens between submitting a frame and GPU completion? | [Frame lifecycle](frame-lifecycle.md) |
| How do pass outputs become shader inputs? | [Render graph](render-graph.md) |
| How are material values and sampled resources bound? | [Shader bindings](shader-bindings.md) |
| How does the forward path plan light and shadows? | [Forward lighting](lighting.md) |
| Where does HDR radiance become SDR? | [Post-processing](post-processing.md) |
| How is the bloom texture filtered? | [Bloom](post-processing.md#bloom) |
