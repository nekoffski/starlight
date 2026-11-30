#include "lighting/metallic_roughness.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 color = sampleBaseColor(input.uv).rgb;
    return float4(shadeMetallicRoughness(input, color, 1.0, 1.0), 1.0);
}
