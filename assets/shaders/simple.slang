#include "textured.slangh"
#include "lighting/forward_lighting.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float lighting = forwardLightFactor(input.worldNormal, 1.0);
    float4 color = sampleBaseColor(input.uv);
    return float4(color.rgb * lighting, color.a);
}
