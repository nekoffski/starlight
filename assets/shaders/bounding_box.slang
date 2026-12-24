#include "sampled_depth.slangh"

// Texture capacity matches renderer/core/Texture.hh.
struct Resources {
    [SampledDepth] DepthTexture2D depthTextures[64];
};
ParameterBlock<Resources> resources;

struct DepthIndex {
    uint4 indices;
};
ConstantBuffer<DepthIndex> sceneDepthIndex;

struct ViewParameters {
    float4x4 worldToView;
    float4x4 viewToClip;
};
ConstantBuffer<ViewParameters> view;

struct BoxParameters {
    float4 center;
    float4 halfExtents;
    float4 color;
};
ConstantBuffer<BoxParameters> box;

[shader("vertex")]
float4 vertexMain(float3 position : POSITION) : SV_Position {
    float3 worldPosition = box.center.xyz + (2.0 * position) * box.halfExtents.xyz;
    return mul(view.viewToClip, mul(view.worldToView, float4(worldPosition, 1.0)));
}

[shader("fragment")]
float4 fragmentMain(float4 fragmentPosition : SV_Position) : SV_Target {
    float sceneDepth = resources.depthTextures[sceneDepthIndex.indices.x].Load(
        int3(int2(fragmentPosition.xy), 0)
    );
    // Keep coincident edges despite small rasterization differences.
    static const float depthBias = 0.000001;
    if (fragmentPosition.z > sceneDepth + depthBias) {
        discard;
    }
    return box.color;
}
