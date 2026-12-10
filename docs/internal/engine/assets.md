# Assets

## Queue, create, publish

Shader, texture, sampler, and geometry records live in typed stores on the
engine thread. Creation registers a record before submitting renderer work.
The renderer command owns the upload inputs. Its future reports the
render-thread result. An asset reference sees that handle after the engine
thread collects it during `AssetSystem::update()`.
[AssetStore](../../../src/engine/starlight/asset/AssetStore.hh) ·
[RendererProxy](../../../src/engine/starlight/renderer/RendererProxy.cpp) ·
[Asset](../../../src/engine/starlight/asset/Asset.hh)

Live shader references loaded from the same cache key share their record. The
cache retains a weak reference and preserves the path semantics used for loading
and reload, including symlink parents. Samplers and textures have separate
records. A [material binding](shader-bindings.md#sampled-resources) pairs
their references.
[AssetSystem](../../../src/engine/starlight/asset/AssetSystem.cpp)

## Replace and retire

A successful replacement publishes a new handle and advances the record's
version. A failed replacement leaves the previous handle usable. The material
check compares the captured shader version and sampled handles against the
published values, so preparation rejects a material made stale by replacement.
[Asset](../../../src/engine/starlight/asset/Asset.hh) ·
[Material validation](../../../src/engine/starlight/asset/Material.cpp)

When the store holds the last reference, it retires the current resource during
an update. Pending creation stays tracked until the result can be collected.
If the renderer rejects a retirement command, the store keeps the handle for a
later retry. Accepted retirement runs on the render thread and follows the
[frame lifetime rules](frame-lifecycle.md). Asset shutdown rejects live
references and finishes pending work while the renderer is still running.
[AssetStore](../../../src/engine/starlight/asset/AssetStore.hh) ·
[AssetSystem](../../../src/engine/starlight/asset/AssetSystem.cpp)

At startup `waitForPending()` uses `flushPendingFrames()` to wait for queued
creation commands, runs one asset update to publish results, then uses the
same barrier to wait for cleanup commands. Creation failures remain on their
individual references.
[Lifecycle tests](../../../src/engine/tests/asset/AssetSystem.test.cpp) ·
[Allocation and rollback tests](../../../src/engine/tests/asset/AssetAllocation.test.cpp)

## Model import

Static glTF import validates the decoded model before uploading geometry. An
override supplies one material. The shader overload builds materials from
authored inputs. The asset layer publishes the geometry and materials before
constructing meshes and the node hierarchy. Partially created resources follow
the same lifecycle as other assets when import fails.
[glTF loader](../../../src/engine/starlight/asset/loaders/GltfLoader.cpp) ·
[AssetSystem import](../../../src/engine/starlight/asset/AssetSystem.cpp) ·
[Import tests](../../../src/engine/tests/asset/AssetSystem.test.cpp)

## Environment maps

`loadTexture(path)` accepts a Radiance `.hdr` panorama and queues a linear
RGBA16F cubemap. `loadEnvironmentMap(path)` decodes the panorama once and also
bakes diffuse irradiance as nine RGB spherical harmonics coefficients. The
returned radiance texture follows normal asset publication. The coefficients
are CPU values.
[AssetSystem](../../../src/engine/starlight/asset/AssetSystem.cpp) ·
[Panorama loader](../../../src/engine/starlight/asset/loaders/HdrPanoramaLoader.cpp) ·
[Panorama tests](../../../src/engine/tests/asset/HdrPanoramaLoader.test.cpp)
