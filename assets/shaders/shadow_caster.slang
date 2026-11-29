#include "transform.slangh"
#include "lighting/shadow_view.slangh"

[shader("vertex")]
float4 vertexMain(float3 position) : SV_Position {
    float4 worldPosition = mul(transform.modelToWorld, float4(position, 1.0));
    return mul(shadowView.worldToShadowClip, worldPosition);
}
