# 5. Forward lighting

The forward path plans lighting for the captured scene and its views before
recording begins. It builds shared light inputs and any shadow passes the
color draws can use.

## 5.1 Pack light inputs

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

## 5.2 Plan shadow producers

Shadow settings register ordinary shaders that can cast as rigid geometry
or use a receiver variant. A caster also opts in through its material.
The planner can omit depth work when no eligible receiver or caster uses it.

| Light | Depth producer |
| --- | --- |
| Directional | One map for each consuming view with camera matrices. The projection fits that camera's truncated frustum. Caster reach extends coverage toward the light for off-camera casters. |
| Point | Six 90-degree face passes around the light position. The views share the stored depth cube. |

Receiver draws read the map from the render graph. Directional writers and
receivers share a projection matrix. Point sampling uses the dominant
light-to-receiver component for projected depth. Light range and receiver
bias use world-space distance. Combined receiver shaders receive disabled
inputs for a shadow type they cannot use in that view.
[Shadow planning](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Point shadow sampling](https://github.com/nekoffski/starlight/blob/main/assets/shaders/lighting/point_shadow_sampling.slangh)

## 5.3 Fill the background

With a skybox and camera, the path adds a fullscreen sky batch after the opaque
batch. Depth equality keeps the sky behind opaque pixels. The shader samples
the color cubemap along a world-space ray derived from the camera projection
and orientation. It outputs linear radiance into the same color attachment as
the opaque scene.
[Skybox draw](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/renderer/sky/SkyboxDrawFactory.cpp)
