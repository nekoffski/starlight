# 4. Assets

`Application::assets()` gives the host access to shader, texture, sampler,
and geometry references. A reference keeps the asset alive on the engine
thread. Its renderer handle becomes usable once creation has been published.

## 4.1 Load before building a scene

Queue the assets you need, call `waitForPending()` during startup, then
check each required handle. A successful wait means the pending work was
collected. A creation error is still reported through its asset reference.
During the frame loop, `Application::pump()` updates the asset system.

```cpp
auto& assets = app.assets();
const auto shader = kc::unwrap(
    assets.loadShader("shaders/metallic_roughness.metallib"));
kc::unwrap(assets.waitForPending());
const auto shaderHandle = kc::unwrap(shader.handle());
```

The sandbox uses `kc::unwrap()` for setup failures. A host that needs to keep
running can handle each `Result` and report which asset failed.
[AssetSystem interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/AssetSystem.hh)

## 4.2 Choose texture data and sampling

Use `createTexture(data)` for a procedural or decoded upload. Color uploads
have one mip level. Metal samples linear or sRGB RGBA8 2D textures and linear
RGBA16F cubemaps. Use an sRGB texture for encoded base-color pixels so sampling
decodes them to linear values. A sampler controls filtering and address mode
independently of the texture.
[Texture types](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/core/Texture.hh)

Use `loadTexture(path)` for a Radiance `.hdr` panorama. The loader expects a
2:1, top-to-bottom RGBE image and queues a cubemap with 256-pixel faces. World
negative Z faces the panorama center. Use `loadEnvironmentMap(path)` to
obtain that cubemap plus diffuse irradiance from the same panorama.
[Panorama loader](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/HdrPanoramaLoader.cpp)

## 4.3 Replace or release

`ShaderRef::reload()` and `TextureRef::replace()` request new backing resources.
Texture replacement takes a full upload with the same texture shape. A second
replacement while one is pending reports `assetBusy`. A failed replacement
keeps the previous handle usable. After successful publication, rebuild material
bindings that captured the old handle or shader version. Release host-held
asset references before application shutdown so the renderer can retire them.
[Asset lifecycle](https://github.com/nekoffski/starlight/blob/main/docs/internal/engine/assets.md)
