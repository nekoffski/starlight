struct TriangleParameters {
    float4 ab;
    float4 c;
    float4 color;
};
ConstantBuffer<TriangleParameters> triangle;

[shader("vertex")]
float4 vertexMain(float2 position : POSITION) : SV_Position {
    // The shared fullscreen primitive has corners (-1,-1), (3,-1), (-1,3).
    float2 uv = (position + 1.0) * 0.25;
    float2 a = triangle.ab.xy;
    return float4(a + uv.x * (triangle.ab.zw - a) + uv.y * (triangle.c.xy - a), 0.0, 1.0);
}

[shader("fragment")]
float4 fragmentMain() : SV_Target {
    return triangle.color;
}
