#define DIRECTIONAL_SHADOWS
#define POINT_SHADOWS
#include "lighting/point_shadow_sampling.slangh"
#include "lighting/shadow_sampling.slangh"
#include "lighting/metallic_roughness.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 color = sampleBaseColor(input.uv).rgb;
    return float4(shadeMetallicRoughness(input, color), 1.0);
}
