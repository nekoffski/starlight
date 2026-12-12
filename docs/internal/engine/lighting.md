# Forward lighting

## Direct light

The stock forward path packs at most one directional light and one point
light into shared shader blocks. Additional lights cause a preparation error.
The `forwardLighting` shader block carries the directional light's normalized
direction and intensity. The point block carries position, range, color, and
intensity.
[Light parameters](../../../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp)

## Shadows

The planner distinguishes shadow casters from receiver shaders. A rigid
caster uses its model transform with a depth shader. The bindings of each
registered receiver determine which maps it can sample.
Views with a typed camera can get a directional depth pass fitted to the
camera's coverage. Point shadows render six faces of one depth cube shared by
the views in the plan. The consumer obtains the stored map through the
[render graph](render-graph.md#frame-local-attachments).
[Lighting planner](../../../src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Directional fit](../../../src/engine/starlight/renderer/lighting/DirectionalShadowProjection.cpp) ·
[Point projection](../../../src/engine/starlight/renderer/lighting/PointShadowProjection.cpp)

The planner schedules shadow passes only when an eligible light, a compatible
receiver, and a contributing caster are present. The scheduled point cube and
the directional pass for each view determine which views use shadow receiver
draws. A combined receiver in a view without a camera can sample the shared
point cube with a disabled directional depth input. A receiver with only a
directional map receives disabled point inputs if its shader declares them.
[Forward shadow tests](../../../src/engine/tests/renderer/ForwardRenderPath.test.cpp)

## Diffuse environment light

The planner packs the scene's irradiance coefficients into a shared block.
The stock metallic-roughness shader evaluates those coefficients against the
world normal for a diffuse contribution. Coefficients from an
[environment map](assets.md#environment-maps) can be supplied independently
of the visible skybox.
[Lighting planner](../../../src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Material shader](../../../assets/shaders/lighting/metallic_roughness.slangh)
