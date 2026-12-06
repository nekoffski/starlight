# 5. Assets and resource lifetime

Asset references keep engine-thread records alive. Renderer handles name
resources on the render thread. A frame may keep using a handle after the host
releases its last asset reference.

<figure>
  <img src="../figures/texture-lifetime.svg" alt="UML sequence diagram. The caller receives a pending TextureRef once creation is queued. AssetSystem publishes the handle on an update after the render thread fulfills the creation future. After the last external reference is released, another update queues destruction. The render thread drains accepted frames, waits for Metal frame slots to become idle, and destroys the texture.">
  <figcaption><strong>Figure 5.1</strong> A texture's lifetime on Metal. Queuing creation returns a pending reference. The render thread fulfills the promise. An asset update reads the corresponding future and publishes the handle. A later update queues retirement once the store holds the last reference.</figcaption>
</figure>

<section class="page-start">

## 5.1 Creation and publication

The asset store registers a record before queueing work. Creation commands
own their inputs, including shader bytes, pixels, and geometry. At startup
`waitForPending()` flushes the renderer, runs one asset update, then flushes
again for cleanup. Check the asset reference for any creation error.

Live shader references loaded through the same cache key share their record.
The cache keeps a weak reference and preserves traversal through symlinked
parents when loading or reloading a shader.
[Asset system](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/AssetSystem.cpp) ·
[Asset store](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/AssetStore.hh) ·
[Renderer proxy](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/RendererProxy.cpp)

## 5.2 Texture data and sampling

Texture data and sampling policy have separate lifetimes. The upload command owns the source pixels until the backend creates the
texture in the specified format. A sampler supplies filtering and address modes and can be
shared by multiple textures. Metal supports one mip level for asset uploads.
An sRGB RGBA8 upload is decoded to linear color when sampled, while an RGBA16F
cubemap can preserve HDR radiance.

The Radiance loader reads a 2:1 RGBE panorama and produces six square faces.
`loadTexture()` returns the cubemap asset. `loadEnvironmentMap()` also returns
nine RGB spherical harmonics coefficients baked from the same source. The
coefficients are CPU values and can light the scene independently of the visible
skybox.

[Upload formats](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/core/Texture.hh) ·
[Panorama loader](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/HdrPanoramaLoader.cpp)

## 5.3 Replacement and retirement

A texture replacement queues a full upload of the same shape. An already
pending upload prevents a second replacement. A successful replacement
advances the asset version and retires the previous handle. A failed replacement leaves that handle usable. The asset store retains
releases that the renderer rejects so it can try again on update.

Frame requests copy inputs and carry non-owning GPU handles. Keep asset owners
alive through frame acceptance. The renderer drains accepted plans before it
waits for GPU work to finish. Surface destruction replies after detaching
the target so the window provider can be released on its owning thread.
[Asset publication](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Asset.hh) ·
[Retirement](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/Renderer.cpp)

## 5.4 Shutdown

The host releases scene and asset owners first. Asset shutdown rejects live
references and finishes pending work while the renderer is still running.
The executor closes its command queue, drains work, and joins its worker.
The rendering system then waits for GPU completion.
[Asset shutdown](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/AssetSystem.cpp) ·
[Render shutdown](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/RenderingSystem.cpp)

[Texture lifecycle tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/asset/AssetSystem.test.cpp) ·
[Accepted frame retirement tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/Textures.test.cpp)

</section>
