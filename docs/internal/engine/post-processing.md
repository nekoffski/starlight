# Post-processing

## HDR input

The stock forward path can render directly to a surface or enable tone mapping
for one view. The HDR path renders the scene, including the skybox when enabled,
into a linear RGBA16F color texture with matching depth. The plan records the
expected drawable extent. Recording drops the HDR work before allocating its
frame-local attachments if the drawable is unavailable or has changed size.
[Forward path](../../../src/engine/starlight/renderer/frame/ForwardRenderPath.cpp) ·
[Drawable preflight](../../../src/engine/starlight/renderer/frame/DrawListEncoder.cpp)

## Bloom

Bloom appends three fullscreen passes. Extraction takes the bright contribution
from each valid pixel in a 2×2 source footprint and averages it into a half-size
image, with odd extents rounded up. The shader uses the maximum RGB channel with
a threshold of 1 and a soft knee of 0.25. Horizontal and vertical passes
blur that image using a nine-tap kernel and clamp at the image edges.
[Bloom assembly](../../../src/engine/starlight/renderer/postprocess/Bloom.cpp) ·
[Extraction shader](../../../assets/shaders/postprocess/bloom_extract.slang) ·
[Blur shader](../../../assets/shaders/postprocess/bloom_blur.slang)

As it appends each pass, `Bloom::append()` attaches the fullscreen draw and declares the
[frame-local output](render-graph.md#frame-local-attachments) that the next
pass reads. It returns the final output ID for tone mapping. When bloom is
disabled, both tone-mapping inputs refer to scene color and zero bloom strength
skips the second sample.
[Forward composition](../../../src/engine/starlight/renderer/frame/ForwardRenderPath.cpp)

## Tone mapping

After the HDR scene and any bloom passes, `ToneMapping::append()` adds the
fullscreen draw and its surface pass. It selects the new draw's position in
the frame when it appends the pass.
[Tone-mapping assembly](../../../src/engine/starlight/renderer/postprocess/ToneMapping.cpp)

The fullscreen shader upsamples bloom in normalized coordinates, adds it to
scene radiance using the configured strength, applies exposure, then evaluates
PBR Neutral. It returns linear SDR values. Metal's sRGB surface encodes them
on store.
[Tone-mapping shader](../../../assets/shaders/postprocess/tone_mapping.slang) ·
[Metal surface format](../../../src/engine/starlight/platform/metal/MetalResourcePool.cpp) ·
[Metal bloom tests](../../../src/engine/tests/renderer/MetalBloom.test.cpp) ·
[Metal tone-mapping tests](../../../src/engine/tests/renderer/MetalToneMapping.test.cpp)
