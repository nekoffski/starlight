#include "lighting/metallic_roughness.slangh"
#include "lighting/point_shadow_sampling.slangh"
#include "lighting/shadow_sampling.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 color = sampleBaseColor(input.uv).rgb;
    float directionalVisibility = shadowVisibility(input.worldPosition);
    float4 point = forwardPointLight.positionAndRange;
    float pointVisibility = pointShadowVisibility(input.worldPosition - point.xyz, point.w);
    return float4(shadeMetallicRoughness(input, color, directionalVisibility, pointVisibility), 1.0);
}
