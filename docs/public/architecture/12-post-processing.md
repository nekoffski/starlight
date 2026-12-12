# 12. Post-processing

The HDR path preserves linear scene radiance through the scene pass and
then maps it to the output surface. Bloom filters that radiance before
tone mapping.

## 12.1 Select HDR output

The stock HDR path requires one view with a valid drawable extent. It records
the opaque scene and any enabled skybox into a full-size RGBA16F color texture
with matching depth. The render graph stores color so later passes can sample it. Metal
checks the actual drawable before recording the graph.
[Forward render path](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/frame/ForwardRenderPath.cpp)

Direct rendering writes linear fragment output to an sRGB surface. Values
above the surface range cannot carry additional highlight detail. HDR delays
that conversion so the fullscreen pass can map bright values into the
display range. The HDR scene depth attachment is discarded after the scene
pass because the post-processing passes only sample color.

## 12.2 Generate bloom

The extraction pass pulls out bright color from each valid pixel in a 2×2
footprint, then writes the average to a half-size texture. Odd dimensions
round up. The bright filter uses the peak RGB channel, a threshold of 1, and
a soft knee of 0.25. Horizontal and vertical passes blur the result with
nine taps per axis and clamp samples at the edges. `Bloom::append()` adds
each pass with its own fullscreen draw list and returns the final color
ID. Tone mapping reads that output through a declared frame color dependency.
[Bloom passes](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/postprocess/Bloom.cpp)

<figure>
  <img src="../figures/hdr-pass-flow.svg" alt="Render pass dataflow. HDR scene color feeds tone mapping directly. With bloom, it also feeds extract, horizontal blur, then vertical blur, whose output joins tone mapping. Tone mapping writes linear SDR to the sRGB surface.">
  <figcaption><strong>Figure 12.1</strong> The HDR pass graph. Full-size scene color always reaches tone mapping. The optional bloom branch adds three half-size passes.</figcaption>
</figure>

<section class="page-start">

## 12.3 Extract before averaging

Let `c` be a pixel's linear RGB after the shader sanitizes its channels.
The bright filter uses the peak channel `p`, threshold `t = 1`, and knee
parameter `k = 0.25`. The clamped term `s` controls the soft transition.

```math
\begin{gathered}
p = \max(c_r,c_g,c_b), \qquad s = \operatorname{clamp}(p-t+k,0,2k) \\
E(\mathbf{c}) =
\begin{cases}
\mathbf{0}, & p \le t-k \\
\dfrac{\max\!\left(s^2/(4k),\,p-t\right)}{p}\,\mathbf{c}, & p > t-k
\end{cases}
\end{gathered}
```

For each half-size output pixel, `F` contains the valid source pixels
in its 2×2 footprint. The downsampled RGB `D` is the mean of their extracted
contributions.

```math
\mathbf{D} = \frac{1}{|F|} \sum_{i\in F} E(\mathbf{c}_i)
```

Four grayscale samples of 2.0, 0.0, 0.0, and 0.0 give a contribution of
0.25 per channel. Averaging the original pixels first would yield 0.5,
below the filter's 0.75 cutoff. The order preserves small highlights.

Each blur pass uses the normalized weights
`[1, 8, 28, 56, 70, 56, 28, 8, 1] / 256` along one axis. Combining horizontal
and vertical passes spreads the light in two dimensions.

[Extraction shader](https://github.com/nekoffski/starlight/blob/main/assets/shaders/postprocess/bloom_extract.slang) ·
[Blur shader](https://github.com/nekoffski/starlight/blob/main/assets/shaders/postprocess/bloom_blur.slang) ·
[Bloom readback tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/MetalBloom.test.cpp)

## 12.4 Map to the surface

The fullscreen shader loads scene color at the current pixel. It samples
bloom bilinearly in normalized coordinates so odd extents align with the
view. It scales bloom by the configured strength before adding it. With
bloom disabled, the path binds scene color for both inputs and sets strength
to zero, so the shader skips the bloom sample.

`S` is the linear scene color at the pixel, `B` is the upsampled linear
bloom color, `b` is bloom strength, and `e` is the exposure multiplier.

```math
\mathbf{C}_{\mathrm{SDR}} = \operatorname{PBRNeutral}\!\left(
  e\left[\mathbf{S} + b\,\mathbf{B}\right]
\right)
```

Exposure is applied after extraction and blur, so it leaves the set of
pixels contributing to bloom unchanged. PBR Neutral compresses bright
values toward display white and partially desaturates compressed highlights.
The shader writes linear SDR. The sRGB surface applies the output encoding
on store.

[Tone-mapping shader](https://github.com/nekoffski/starlight/blob/main/assets/shaders/postprocess/tone_mapping.slang) ·
[Tone-mapping readback tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/MetalToneMapping.test.cpp)

</section>
