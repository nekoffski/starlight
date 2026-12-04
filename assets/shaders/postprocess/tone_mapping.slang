#include "linear_radiance.slangh"

// Resource table capacity matches renderer/core/Texture.hh.
struct Resources {
    Texture2D<float4> textures[64];
};
ParameterBlock<Resources> resources;

struct ColorIndex {
    uint4 indices;
};
ConstantBuffer<ColorIndex> sceneColorIndex;

struct ToneMappingParameters {
    float4 exposure;
};
ConstantBuffer<ToneMappingParameters> toneMapping;

// Khronos PBR Neutral, with linear Rec.709 input and output.
float3 mapPbrNeutral(float3 color) {
    const float fresnelOffset = 0.04;
    const float shoulderStart = 0.8 - fresnelOffset;
    const float desaturation = 0.15;

    float lowest = min(color.r, min(color.g, color.b));
    float offset = lowest < 2.0 * fresnelOffset
        ? lowest - lowest * lowest / (4.0 * fresnelOffset)
        : fresnelOffset;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));
    if (peak <= shoulderStart) {
        return color;
    }

    float headroom = 1.0 - shoulderStart;
    float mappedPeak = 1.0 - headroom * headroom / (peak - shoulderStart + headroom);
    float preserveColor = 1.0 / (1.0 + desaturation * (peak - mappedPeak));
    return lerp(float3(mappedPeak), color * (mappedPeak / peak), preserveColor);
}

[shader("vertex")]
float4 vertexMain(float2 position : POSITION) : SV_Position {
    return float4(position, 0.0, 1.0);
}

[shader("fragment")]
float4 fragmentMain(float4 position : SV_Position) : SV_Target {
    float3 hdr = resources.textures[sceneColorIndex.indices.x].Load(
        int3(int2(position.xy), 0)
    ).rgb;
    float3 radiance = finiteRadiance(hdr);
    return float4(mapPbrNeutral(radiance * toneMapping.exposure.x), 1.0);
}
