#include "textured.slangh"

struct DirectionalLightParameters {
    float4 directionToLightAndIntensity;
};
ConstantBuffer<DirectionalLightParameters> light;

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 normal = normalize(input.worldNormal);
    float4 directionAndIntensity = light.directionToLightAndIntensity;
    float diffuse = saturate(dot(normal, directionAndIntensity.xyz));
    float lighting = 0.25 + directionAndIntensity.w * diffuse;
    float4 color = sampleBaseColor(input.uv);
    return float4(color.rgb * lighting, color.a);
}
