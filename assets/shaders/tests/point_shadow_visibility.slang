#include "../lighting/forward_point_light.slangh"
#include "../lighting/point_shadow_sampling.slangh"

struct VertexOutput {
    float4 position : SV_Position;
    nointerpolation float3 worldProbe : TEXCOORD0;
};

[shader("vertex")]
VertexOutput vertexMain(float2 position, float3 worldProbe) {
    VertexOutput output;
    output.position = float4(position, 0.0, 1.0);
    output.worldProbe = worldProbe;
    return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 lightToProbe = input.worldProbe - forwardPointLight.lights[0].positionAndRange.xyz;
    float visibility = pointShadowVisibility(lightToProbe, forwardPointLight.lights[0].positionAndRange.w, 0);
    return float4(visibility, visibility, visibility, 1.0);
}
