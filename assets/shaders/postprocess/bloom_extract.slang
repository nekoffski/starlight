#include "bloom_filter.slangh"
#include "linear_radiance.slangh"

float3 extractBrightColor(float3 color) {
    const float threshold = 1.0;
    const float knee = 0.25;
    float peak = max(color.r, max(color.g, color.b));
    if (peak <= threshold - knee) {
        return float3(0.0);
    }

    float soft = clamp(peak - threshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    return color * (max(soft, peak - threshold) / peak);
}

[shader("fragment")]
float4 fragmentMain(float4 position : SV_Position) : SV_Target {
    Texture2D<float4> source = resources.textures[bloomSource.indices.x];
    uint width;
    uint height;
    source.GetDimensions(width, height);

    uint2 origin = uint2(position.xy) * 2;
    float3 sum = float3(0.0);
    uint count = 0;
    for (uint y = 0; y < 2; ++y) {
        for (uint x = 0; x < 2; ++x) {
            uint2 pixel = origin + uint2(x, y);
            if (pixel.x < width && pixel.y < height) {
                float3 hdr = source.Load(int3(pixel, 0)).rgb;
                sum += extractBrightColor(finiteRadiance(hdr));
                ++count;
            }
        }
    }
    return float4(sum / float(max(count, 1u)), 1.0);
}
