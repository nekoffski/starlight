#pragma once

namespace sl::test {

inline constexpr auto skyboxShaderReflection = R"({
        "entryPoints": [
            {"stage": "vertex", "name": "vertexMain", "parameters": []},
            {"stage": "fragment", "name": "fragmentMain"}
        ],
        "globalScope": {"parameters": [
            {"name": "skyboxView", "binding": {"index": 1}, "type": {
                "kind": "constantBuffer", "elementVarLayout": {"type": {
                    "sizes": [{"kind": "uniform", "value": 64}], "fields": []
                }}
            }},
            {"name": "skyboxTextures", "binding": {"index": 2}, "type": {
                "kind": "constantBuffer", "elementVarLayout": {"type": {
                    "sizes": [{"kind": "uniform", "value": 16}], "fields": []
                }}
            }},
            {"name": "resources", "binding": {"index": 0}, "type": {
                "kind": "parameterBlock", "elementVarLayout": {"type": {
                    "sizes": [{"kind": "uniform", "value": 1024}], "fields": [
                        {"binding": {"offset": 0}, "type": {
                            "kind": "array", "elementCount": 64, "uniformStride": 8,
                            "elementType": {"kind": "resource", "baseShape": "textureCube",
                                "resultType": {"kind": "vector", "elementCount": 4,
                                    "elementType": {"kind": "scalar", "scalarType": "float32"}}
                            }
                        }},
                        {"binding": {"offset": 512}, "type": {
                            "kind": "array", "elementCount": 64, "uniformStride": 8,
                            "elementType": {"kind": "samplerState"}
                        }}
                    ]
                }}
            }}
        ]}
    })";

}  // namespace sl::test
