#include "bloom_filter.slangh"

struct BloomAxis {
    int4 direction;
};
ConstantBuffer<BloomAxis> bloomAxis;

[shader("fragment")]
float4 fragmentMain(float4 position : SV_Position) : SV_Target {
    // Nine binomial taps form a normalized approximation to a Gaussian.
    const float weights[9] = {1, 8, 28, 56, 70, 56, 28, 8, 1};
    const int radius = 4;
    const float inverseWeight = 1.0 / 256.0;
    Texture2D<float4> source = resources.textures[bloomSource.indices.x];
    uint width;
    uint height;
    source.GetDimensions(width, height);

    int2 basePixel = int2(position.xy);
    int2 maxPixel = int2(width, height) - 1;
    float3 sum = float3(0.0);
    for (int tap = -radius; tap <= radius; ++tap) {
        int2 pixel = clamp(basePixel + tap * bloomAxis.direction.xy, int2(0), maxPixel);
        sum += source.Load(int3(pixel, 0)).rgb * weights[tap + radius];
    }
    return float4(sum * inverseWeight, 1.0);
}
