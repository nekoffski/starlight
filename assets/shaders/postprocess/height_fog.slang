#include "../sampled_depth.slangh"
#include "linear_radiance.slangh"

// Resource table capacity matches renderer/core/Texture.hh.
struct Resources {
    Texture2D<float4> textures[64];
    [SampledDepth] DepthTexture2D depthTextures[64];
};
ParameterBlock<Resources> resources;

struct TextureIndex {
    uint4 indices;
};
ConstantBuffer<TextureIndex> sceneColorIndex;
ConstantBuffer<TextureIndex> sceneDepthIndex;

struct HeightFogParameters {
    float4x4 clipToRay;
    float4 colorAndDensity;
    float4 layer; // Eye height relative to base, falloff, distance limit.
    float4 inverseDepth; // Reciprocal near and far distances on the view axis.
};
ConstantBuffer<HeightFogParameters> heightFog;

struct VertexOutput {
    float4 position : SV_Position;
    float3 ray : TEXCOORD0;
};

[shader("vertex")]
VertexOutput vertexMain(float2 position : POSITION) {
    VertexOutput output;
    output.position = float4(position, 0.0, 1.0);
    output.ray = mul(heightFog.clipToRay, float4(position, 0.0, 1.0)).xyz;
    return output;
}

// Average relative density along the segment. Sort by height so every
// exponential has a nonpositive argument, even when looking down.
float averageDensity(float eye, float rise, float falloff) {
    float low = eye + min(0.0, rise);
    float high = eye + max(0.0, rise);
    if (high <= 0.0 || falloff == 0.0) {
        return 1.0;
    }

    // Only the part above the base decays. For nearly level rays use the
    // series at zero to avoid cancellation and the horizontal singularity.
    float above = low < 0.0 ? saturate(high / abs(rise)) : 1.0;
    float q = falloff * (abs(rise) * above);
    float mean = q < 0.001 ? 1.0 - 0.5 * q : (1.0 - exp(-q)) / q;
    float lowerDensity = exp(-falloff * max(low, 0.0));
    return lerp(1.0, lowerDensity * mean, above);
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    int3 pixel = int3(int2(input.position.xy), 0);
    float4 scene = resources.textures[sceneColorIndex.indices.x].Load(pixel);
    float depth = resources.depthTextures[sceneDepthIndex.indices.x].Load(pixel);

    // Interpolate reciprocal eye depth to retain precision near the far plane.
    float2 inverseDepth = heightFog.inverseDepth.xy;
    float inverseZ = (1.0 - depth) * inverseDepth.x + depth * inverseDepth.y;
    float rayLength = length(input.ray);
    float limit = heightFog.layer.z;
    float distance = depth >= 1.0 ? limit : min(rayLength / inverseZ, limit);
    float rise = (input.ray.y / rayLength) * distance;
    float mean = averageDensity(heightFog.layer.x, rise, heightFog.layer.y);
    float opticalDepth = heightFog.colorAndDensity.w * distance * mean;
    float transmit = exp(-opticalDepth);
    float3 radiance = lerp(heightFog.colorAndDensity.rgb, finiteRadiance(scene.rgb), transmit);
    return float4(radiance, scene.a);
}
