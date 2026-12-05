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
ConstantBuffer<ColorIndex> bloomColorIndex;

struct ToneMappingParameters {
    float4 exposureAndBloom;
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

float3 loadRadiance(Texture2D<float4> image, int2 pixel) {
    return finiteRadiance(image.Load(int3(pixel, 0)).rgb);
}

float4 toneMappedColor(float3 radiance) {
    return float4(mapPbrNeutral(radiance * toneMapping.exposureAndBloom.x), 1.0);
}

float3 sampleBloom(float2 uv) {
    Texture2D<float4> bloom = resources.textures[bloomColorIndex.indices.x];
    uint width;
    uint height;
    bloom.GetDimensions(width, height);

    // Normalized coordinates preserve the view extent for odd dimensions.
    float2 pixel = uv * float2(width, height) - 0.5;
    int2 basePixel = int2(floor(pixel));
    float2 weight = frac(pixel);
    int2 maxPixel = int2(width, height) - 1;
    int2 lo = clamp(basePixel, int2(0), maxPixel);
    int2 hi = clamp(basePixel + 1, int2(0), maxPixel);

    float3 top = lerp(
        loadRadiance(bloom, lo), loadRadiance(bloom, int2(hi.x, lo.y)), weight.x
    );
    float3 bottom = lerp(
        loadRadiance(bloom, int2(lo.x, hi.y)), loadRadiance(bloom, hi), weight.x
    );
    return lerp(top, bottom, weight.y);
}

[shader("fragment")]
float4 fragmentMain(float4 position : SV_Position) : SV_Target {
    Texture2D<float4> scene = resources.textures[sceneColorIndex.indices.x];
    float3 radiance = loadRadiance(scene, int2(position.xy));
    float bloomStrength = toneMapping.exposureAndBloom.y;
    if (bloomStrength > 0.0) {
        uint width;
        uint height;
        scene.GetDimensions(width, height);
        float2 uv = position.xy / float2(width, height);
        radiance += bloomStrength * sampleBloom(uv);
    }
    return toneMappedColor(radiance);
}
