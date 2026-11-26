#include "textured.slangh"

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    return sampleBaseColor(input.uv);
}
