# 5. Materials

A material combines a published shader with reusable parameter values. It can
also retain a texture and sampler so multiple mesh parts can share the same
surface appearance.

## 5.1 Build a material

Choose a shader first. Supply the parameter blocks its reflection declares.
For the sandbox's metallic-roughness shader, pair a base-color texture with
a sampler and provide the surface parameters. The shader multiplies the sampled
color by the base-color factor. Factor-only materials can use a white texture.
[Material demo setup](https://github.com/nekoffski/starlight/blob/main/src/sandbox/MaterialScene.cpp)

```cpp
const auto material = kc::unwrap(sl::MaterialBuilder{}
    .withShader(shader)
    .withBaseColorTexture(texture, sampler)
    .withBaseColor(sl::Vec4f{1.0f})
    .addParameter(sl::Str{sl::MetallicRoughnessParameters::blockName},
                  sl::MetallicRoughnessParameters{})
    .withShadowCasting()
    .build());
```

Here all three asset references are ready. The builder packs the texture
and sampler indices into the stock base-color block. A 2D texture is required
for this binding. Shadow casting also depends on the render path's shader
registration. [Material builder](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/MaterialBuilder.hh)

## 5.2 Choose what each draw supplies

Use material blocks for values shared by many draws. Each model instance
supplies its own transform through request building. The camera supplies
the view values. Custom draws can supply additional named blocks. A name
must appear once in the inputs for a draw, with the size declared by the
shader.

Metallic and roughness values control how the surface responds to lighting.
Emissive radiance is added to the surface color. It can feed bloom in HDR,
while a separate point light illuminates nearby geometry.
[Surface parameters](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/lighting/MetallicRoughnessParameters.hh)

## 5.3 Rebuild stale bindings

Materials share their immutable data through `MaterialRef`. A shader reload
or texture replacement can change the published resource behind a reference.
When request preparation reports a stale material, build a fresh one using
the new published resources.
[Material validation](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/Material.cpp)
