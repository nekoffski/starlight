#include "textured.slangh"
#include "lighting/forward_lighting.slangh"
#include "lighting/shadow_view.slangh"

[__AttributeUsage(_AttributeTargets.Var)]
struct SampledDepthAttribute {};

struct ShadowResources {
    // Capacity matches renderer/core/Texture.hh.
    [SampledDepth] DepthTexture2D textures[64];
};
ParameterBlock<ShadowResources> shadowResources;

struct ShadowDepthParameters {
    uint4 textureIndexAndPadding;
};
ConstantBuffer<ShadowDepthParameters> shadowDepth;

float shadowVisibility(float3 worldPosition) {
    float4 clip = mul(shadowView.worldToShadowClip, float4(worldPosition, 1.0));
    float3 ndc = clip.xyz / clip.w;
    if (any(abs(ndc.xy) > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) {
        return 1.0;
    }

    // Clip Y points up while texture rows increase from the top.
    float2 uv = ndc.xy * float2(0.5, -0.5) + 0.5;
    uint textureIndex = shadowDepth.textureIndexAndPadding.x;
    uint2 dimensions;
    shadowResources.textures[textureIndex].GetDimensions(dimensions.x, dimensions.y);
    uint2 texel = min(uint2(uv * dimensions), dimensions - 1);
    float storedDepth = shadowResources.textures[textureIndex].Load(int3(texel, 0));

    static const float depthBias = 0.001;
    return ndc.z - depthBias <= storedDepth ? 1.0 : 0.0;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float lighting = forwardLightFactor(
        input.worldNormal, shadowVisibility(input.worldPosition)
    );
    float4 color = sampleBaseColor(input.uv);
    return float4(color.rgb * lighting, color.a);
}
