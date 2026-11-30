#include "../sampled_depth.slangh"

struct Resources {
    Texture2D<float4> colors[1];
    [SampledDepth] DepthTexture2D flatDepth[3];
    [SampledDepth] DepthTextureCube cubeDepth[4];
    SamplerState samplers[2];
};
ParameterBlock<Resources> resources;

struct IndexBlock {
    uint4 indices;
};
ConstantBuffer<IndexBlock> draw;
ConstantBuffer<IndexBlock> flatDepthIndex;
ConstantBuffer<IndexBlock> cubeDepthIndex;

[shader("vertex")]
float4 vertexMain(float2 position : POSITION) : SV_Position {
    return float4(position, 0.0, 1.0);
}

[shader("fragment")]
float4 fragmentMain() : SV_Target {
    let nearest = resources.samplers[draw.indices.y];
    float cube = resources.cubeDepth[cubeDepthIndex.indices.x].SampleLevel(
        nearest, float3(0.0, 0.0, 1.0), 0.0
    );
    float flat = resources.flatDepth[flatDepthIndex.indices.x].SampleLevel(
        nearest, float2(0.5), 0.0
    );
    float color = resources.colors[draw.indices.x].SampleLevel(
        nearest, float2(0.5), 0.0
    ).r;
    return float4(cube, flat, color, 1.0);
}
