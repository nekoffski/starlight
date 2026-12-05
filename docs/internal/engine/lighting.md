# Forward lighting

## Direct light

The stock forward path packs at most one directional light and one point
light into shared shader blocks. Additional lights cause a preparation error.
The directional block carries a normalized direction toward the light. The
point block carries position, range, color, and intensity.
[Light parameters](../../../src/engine/starlight/renderer/lighting/ForwardLightingParameters.cpp)

## Shadows

The planner distinguishes shadow casters from receiver shaders. A rigid
caster uses its model transform with a depth shader. A receiver must be
registered for the applicable shadow type and expose its expected bindings.
Views with a typed camera can get a directional depth pass fitted to the
camera's coverage. Point shadows render six faces of one depth cube shared by
the views in the plan. The consumer obtains the stored map through the
[render graph](render-graph.md#frame-local-attachments).
[Lighting planner](../../../src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Directional fit](../../../src/engine/starlight/renderer/lighting/DirectionalShadowProjection.cpp) ·
[Point projection](../../../src/engine/starlight/renderer/lighting/PointShadowProjection.cpp)

When there is no eligible receiver or contributing caster, the planner can
omit the depth work. Combined receiver programs receive disabled inputs for a
shadow type that is unavailable. The renderer tests cover these routes and
receiver shader compatibility.
[Forward shadow tests](../../../src/engine/tests/renderer/Textures.test.cpp)

## Diffuse environment light

The planner packs the scene's irradiance coefficients into a shared block.
The stock metallic-roughness shader evaluates those coefficients against the
world normal for a diffuse contribution. Coefficients from an
[environment map](assets.md#environment-maps) can be supplied independently
of the visible skybox.
[Lighting planner](../../../src/engine/starlight/renderer/lighting/ForwardLighting.cpp) ·
[Material shader](../../../assets/shaders/lighting/metallic_roughness.slangh)
