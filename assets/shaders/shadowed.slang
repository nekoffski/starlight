#include "textured.slangh"
#include "lighting/forward_lighting.slangh"
#include "lighting/shadow_sampling.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float lighting = forwardLightFactor(
        input.worldNormal, shadowVisibility(input.worldPosition)
    );
    float4 color = sampleBaseColor(input.uv);
    return float4(color.rgb * lighting, color.a);
}
