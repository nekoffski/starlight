# 6. Post-processing

Direct rendering writes the scene to an sRGB surface. The HDR path first
stores linear scene color in a texture that can hold values above 1. Its
final pass maps that range to the output surface.

## 6.1 Select HDR output

The stock HDR path requires one view with a valid drawable extent. It records
the opaque scene and skybox into a full-size RGBA16F color texture with matching
depth. The render graph stores color so later passes can sample it. Metal
checks the actual drawable before recording the graph.
[Forward render path](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)

## 6.2 Generate bloom

The extraction pass pulls out bright color from each valid pixel in a 2×2
footprint, then writes the average to a half-size texture. Odd dimensions
round up. The bright filter uses the peak RGB channel, a threshold of 1, and
a soft knee of 0.25. Horizontal and vertical passes blur the result with
nine taps per axis and clamp samples at the edges.
[Bloom passes](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/postprocess/Bloom.cpp)

<figure>
  <img src="../figures/hdr-pass-flow.svg" alt="Render pass dataflow. HDR scene color feeds tone mapping directly. With bloom, it also feeds extract, horizontal blur, then vertical blur, whose output joins tone mapping. Tone mapping writes linear SDR to the sRGB surface.">
  <figcaption><strong>Figure 6.1</strong> The HDR pass graph. Full-size scene color always reaches tone mapping. The optional bloom branch adds three half-size passes.</figcaption>
</figure>

## 6.3 Map to the surface

The fullscreen shader upsamples bloom in normalized coordinates. It adds
the result to scene color using the configured strength, applies exposure,
then evaluates PBR Neutral. Metal encodes the linear SDR result on the final
sRGB surface. With bloom disabled, the path supplies scene color for both
texture inputs and sets strength to zero.
[Tone-mapping shader](https://github.com/nekoffski/starlight/blob/main/assets/shaders/postprocess/tone_mapping.slang)
