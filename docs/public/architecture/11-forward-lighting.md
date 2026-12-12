# 11. Forward lighting

The forward path plans lighting for the captured scene and its views before
recording begins. It builds shared light inputs and any shadow passes the
color draws can use.

## 11.1 Pack light inputs

The stock path accepts up to one directional light and one point light. It
normalizes the direction toward the directional light. For a point light it
copies position, range, color, and intensity into the shader block. An empty
light slot contributes zero. Extra lights fail frame preparation.
[Light parameters](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp)

The metallic-roughness shaders also evaluate the scene's diffuse irradiance.
A Radiance panorama can supply nine RGB spherical harmonics coefficients in
world space. The shader evaluates them along the world normal to estimate
diffuse light from the environment. This contribution is independent of the
visible skybox and accumulates with direct light and surface emission.
[Irradiance loader](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/asset/loaders/HdrPanoramaLoader.cpp) ·
[Shared shading code](https://github.com/nekoffski/starlight/blob/main/assets/shaders/lighting/metallic_roughness.slangh)

## 11.2 Fill the background

With a skybox and camera, the path adds a fullscreen sky draw after the opaque
draws. `Skybox::makeDraw()` supplies a draw group in a separate list whose
depth state tests for equality with far depth. The shader samples
the color cubemap along a world-space ray derived from the camera projection
and orientation. It outputs linear radiance into the same color attachment as
the opaque scene.
[Skybox draw](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/sky/Skybox.cpp)

The skybox and the irradiance coefficients can come from the same HDR panorama,
but the skybox supplies background pixels while irradiance contributes to opaque
surface lighting. Surface emission contributes to the pixel's own radiance.
A point light is a separate input that can illuminate other geometry.

[Shadow eligibility and pass order tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/ForwardRenderPath.test.cpp) ·
[Skybox readback tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/renderer/MetalSkybox.test.cpp)

<section class="page-start">

## 11.3 Plan shadow producers

Shadow settings register ordinary shaders that can cast as rigid geometry
or use a receiver variant. A caster also opts in through its material.
The planner schedules depth work when an eligible light, a compatible
receiver, and a contributing caster are present. All shadow passes share
one immutable caster list. Views using the same receiver programs also
share their scene list.

| Light | Depth producer |
| --- | --- |
| Directional | One map for each consuming view with camera matrices. The projection fits that camera's truncated frustum. Caster reach extends coverage toward the light for off-camera casters. |
| Point | Six 90-degree face passes around the light position. The views share the stored depth cube. |

<figure>
  <img src="../figures/shadow-dependencies.svg" alt="Pass dependency graph. Each of two camera views has its own directional map from that view's depth pass. Six point light depth face passes produce one cube shared by both receiver passes.">
  <figcaption><strong>Figure 11.1</strong> Shadow dependencies for two eligible views in the direct forward path. Directional depth depends on the camera. Point depth depends on the light position and can be shared.</figcaption>
</figure>

Receiver draws read the map from the graph. The directional writer and
receiver use the same world-to-shadow matrix. Point sampling compares projected
depth based on the dominant light-to-receiver component. Range uses radial
distance, and receiver bias is applied along the ray before projection.
Combined shaders receive disabled inputs for an unavailable shadow type.
[Shadow planning](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Point shadow sampling](https://github.com/nekoffski/starlight/blob/main/assets/shaders/lighting/point_shadow_sampling.slangh)

</section>
