struct Resources {
    TextureCube<float4> cubes[64];
    SamplerState samplers[64];
};
ParameterBlock<Resources> resources;

struct SkyboxView {
    float4x4 rayFromClip;
};
ConstantBuffer<SkyboxView> skyboxView;

struct SkyboxTextures {
    uint4 indices;
};
ConstantBuffer<SkyboxTextures> skyboxTextures;

struct VertexOutput {
    float4 position : SV_Position;
    float3 ray : TEXCOORD0;
};

[shader("vertex")]
VertexOutput vertexMain(float2 position : POSITION) {
    VertexOutput output;
    output.position = float4(position, 1.0, 1.0);
    output.ray = mul(skyboxView.rayFromClip, float4(position, 0.0, 1.0)).xyz;
    return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    float3 axis = abs(input.ray);
    float magnitude = max(axis.x, max(axis.y, axis.z));
    if (magnitude == 0.0) {
        discard;
    }
    float3 direction = normalize(input.ray / magnitude);
    float3 color = resources.cubes[skyboxTextures.indices.x].SampleLevel(
        resources.samplers[skyboxTextures.indices.y], direction, 0.0
    ).rgb;
    return float4(color, 1.0);
}
