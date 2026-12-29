# TODO

Record concrete code improvements the operator agrees to defer. Keep manual checks and test runs out of this list. Record the affected paths, the issue and its impact, and a proposed next step. Update an existing entry when it already covers the same issue.

## Renderer

### High priority

- [ ] **Validate window depth before frame admission.** `FrameAttachmentValidator` can accept invalid clear depths or window depth without a single surface color target. Metal then rejects the frame during recording. Check both conditions before queueing and cover rejection through a custom `RenderPath` in `FrameGraph.test.cpp`.
- [ ] **Measure resource retirement stalls.** `Renderer::waitForFrames` drains pending frames and waits for GPU idle on resource release, which can stall the worker during asset churn. Benchmark repeated texture, shader and primitive releases with frames in flight before deciding whether to defer retirement until GPU completion.

### Medium priority

- [ ] **Move render device creation into the application.** `RenderingSystem.cpp` calls `Platform::createRenderDevice`, coupling the renderer to the platform module that implements its RHI. Have `Application` create the device and transfer ownership to `RenderingSystem`.
- [ ] **Track frame outcomes.** An accepted frame can later fail recording or be skipped when its drawable changes. Logs alone make it hard to quantify these outcomes. Add counters for admissions, dropped frames, recording failures and busy-slot retries in `Renderer` and `DrawListEncoder`.

### Low priority

- [ ] **Unify forward render path construction.** `ForwardRenderPathBuilder` stores a complete path and copies it into shared ownership, while `MaterialScene.cpp` and `ShadowDemo.cpp` allocate paths directly. This gives callers two ways to construct the same kind of path. Try storing only settings in the builder and constructing the immutable shared path directly in `build()`. Use the shadow-only callers to judge whether one API can cover both cases while preserving builder reuse.
- [ ] **Document the renderer lifecycle.** Authors of custom render paths must piece together ownership and failure guarantees across several headers. Add a guide under `docs/public/architecture/` tracing a custom `RenderPath` from submission through GPU completion, including pass ordering, persistent resources, frame-local textures and error reporting.
- [ ] **Remove the test-only renderer command.** `RendererNoop` adds a production command and dispatcher branch solely to fill the queue in `AssetSystem.test.cpp`. Use existing commands in a test fixture to preserve queue saturation coverage, then remove the variant and handler.

## Scenes and assets

- [ ] **Clarify scene and asset ownership.** `SceneSession.cpp` registers a model resource before editing the entity, so the editor must undo registration if the edit fails and retire unused models after replacement. Trace model assignment from `AssetSystem` through `SceneResourceLoader` and move registration and cleanup into one engine operation that preserves resources shared by other entities or attachments.

## Scene components

- [ ] **Keep bounding boxes on model entities.** `SceneComponents.cpp` supplies a missing `BoundingBoxComponent` when adding a model, but a later removal through `EntityWriter` can leave a rendered model without bounds for overlays or picking. Enforce the dependency against the final staged components at commit, preserving custom boxes and allowing both components to be removed together.

## Editor scene authoring

- [ ] **Rename entities.** `OutlinerWidget` displays persisted entity names, but the editor only assigns generated names. Add a rename action through `SceneSession` that updates the Outliner and Inspector and records one scene edit.
- [ ] **Delete entities.** Entities can be added but cannot be removed through the editor. Add a delete action through `SceneSession` that removes the entity, updates selection and retires unused model resources.
- [ ] **Duplicate entities.** Repeated scene objects require manually recreating their components. Add a duplicate action through `SceneSession` that copies supported components, shares registered model resources and selects the new entity.
- [ ] **Remove components.** `InspectorWidget` can add and edit components but cannot remove them. Add removal actions through `SceneSession` that preserve component dependencies and retire unused model resources.
- [ ] **Search the Outliner.** Large entity lists are difficult to navigate. Add a name filter to `OutlinerWidget` that preserves selection identity across filtering and scene edits.

## Editor viewport

- [ ] **Frame the selected entity.** Orbit and pan require manual navigation to distant objects. Add a focused viewport shortcut that moves the `ViewportCamera` orbit pivot to the selected entity and frames its model bounds when available.

## Editor assets

- [ ] **Refresh the catalog on filesystem changes.** External edits leave the Assets panel stale until manual refresh. Watch the asset directories and group related notifications into a single `ProjectAssets::refresh` call.
- [ ] **Manage asset files in the editor.** Moving a source without its metadata can break scene references. Add rename, move and delete commands to `AssetsWidget` that keep each source and its metadata together and account for glTF dependencies.
- [ ] **Show model thumbnails.** Similar filenames make models hard to distinguish. Generate previews for visible rows in `AssetsWidget` while keeping catalog discovery independent of rendering.
- [ ] **Show panorama thumbnails.** HDR sources are identified only by filename in `PanoramaPickerDialog`. Generate small previews for visible panorama choices while keeping catalog discovery independent of image decoding and rendering.
- [ ] **Support drag-and-drop model assignment.** The Assets panel cannot pass a selection directly to an entity. Pass the selected GUID to the Inspector's model assignment action once it is available.
- [ ] **Cache converted model data.** Fresh loads repeat glTF decoding. Add a rebuildable disk cache keyed by source content, dependencies, importer version and settings.
