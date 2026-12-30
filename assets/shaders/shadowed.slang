#include "textured.slangh"
#define DIRECTIONAL_SHADOWS
#include "lighting/shadow_sampling.slangh"
#include "lighting/forward_lighting.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 lighting = forwardLightFactor(
        input.worldNormal, input.worldPosition
    );
    float4 color = sampleBaseColor(input.uv);
    return float4(color.rgb * lighting, color.a);
}
