#include "lighting/metallic_roughness.slangh"
#include "lighting/shadow_sampling.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 color = sampleBaseColor(input.uv).rgb;
    float visibility = shadowVisibility(input.worldPosition);
    return float4(shadeMetallicRoughness(input, color, visibility), 1.0);
}
