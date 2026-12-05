struct Resources {
    Texture2D<float4> flat[1];
    TextureCube<float4> cubes[2];
    SamplerState samplers[2];
};
ParameterBlock<Resources> resources;

struct TextureIndices {
    uint4 indices;
};
ConstantBuffer<TextureIndices> draw;

[shader("vertex")]
float4 vertexMain(float2 position : POSITION) : SV_Position {
    return float4(position, 0.0, 1.0);
}

// Each two-pixel strip visits the four texel centers of one face.
float3 directionForFace(uint face, float s, float t) {
    switch (face) {
        case 0: return float3(1, -t, -s);
        case 1: return float3(-1, -t, s);
        case 2: return float3(s, 1, t);
        case 3: return float3(s, -1, -t);
        case 4: return float3(s, -t, 1);
        default: return float3(-s, -t, -1);
    }
}

[shader("fragment")]
float4 fragmentMain(float4 position : SV_Position) : SV_Target {
    uint x = uint(position.x);
    float s = float(x % 2) - 0.5;
    float t = position.y - 1.0;
    float3 direction = directionForFace(x / 2, s, t);
    let nearest = resources.samplers[draw.indices.z];
    float3 color = resources.cubes[draw.indices.y].SampleLevel(
        nearest, direction, 0.0
    ).rgb;
    float alpha = resources.flat[draw.indices.x].SampleLevel(
        nearest, float2(0.5), 0.0
    ).r;
    return float4(color, alpha);
}
