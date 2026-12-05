#include "starlight/asset/loaders/ShaderReflection.hh"

#include <gtest/gtest.h>

#include <kcore/Enum.hh>
#include <limits>

#include "starlight/renderer/core/Texture.hh"

namespace {

using kc::Json;
using sl::ShaderReflection;

template <typename Stage>
concept SupportsBitwiseOr = requires(Stage stage) { stage | stage; };

static_assert(not SupportsBitwiseOr<sl::ShaderStage>);

Json vertexEntryPoint() {
    return Json::parse(R"({
        "name": "vertexMain", "stage": "vertex", "parameters": [
            {"binding": {"index": 7}, "type": {
                "kind": "vector", "elementCount": 3,
                "elementType": {"scalarType": "float32"}
            }},
            {"binding": {"index": 2}, "type": {
                "kind": "vector", "elementCount": 4,
                "elementType": {"scalarType": "float32"}
            }},
            {"name": "vertexID", "type": {"kind": "scalar", "scalarType": "uint32"}}
        ]
    })");
}

Json uniformBlock() {
    return Json::parse(R"({
        "name": "draw", "binding": {"index": 1}, "type": {
            "kind": "constantBuffer", "elementVarLayout": {"type": {
                "sizes": [{"kind": "uniform", "value": 16}], "fields": []
            }}
        }
    })");
}

Json resourceBlock() {
    return Json::parse(R"({
        "name": "resources", "binding": {"index": 0}, "type": {
            "kind": "parameterBlock", "elementVarLayout": {"type": {
                "sizes": [{"kind": "uniform", "value": 1024}], "fields": [
                    {"binding": {"offset": 0}, "type": {
                        "kind": "array", "elementCount": 64, "uniformStride": 8,
                        "elementType": {"kind": "resource", "baseShape": "texture2D"}
                    }},
                    {"binding": {"offset": 512}, "type": {
                        "kind": "array", "elementCount": 64, "uniformStride": 8,
                        "elementType": {"kind": "samplerState"}
                    }}
                ]
            }}
        }
    })");
}

Json metadataWithBlock(Json block) {
    return {
        {"entryPoints", Json::array()},
        {"globalScope", {{"parameters", Json::array({std::move(block)})}}}
    };
}

void expectInvalid(const Json& metadata) {
    SCOPED_TRACE(metadata.dump());
    const auto reflection = ShaderReflection::parse(metadata);
    ASSERT_FALSE(reflection);
    EXPECT_EQ(reflection.error().code(), sl::ErrorCode::shaderParsingError);
}

TEST(ShaderReflection, ReadsNumericArraysAsConstantBufferData) {
    auto block = uniformBlock();
    auto& layout = block["type"]["elementVarLayout"]["type"];
    layout["sizes"][0]["value"] = 144;
    layout["fields"] = Json::parse(R"([
        {"type": {"kind": "array", "elementCount": 9,
                  "elementType": {"kind": "vector", "elementCount": 4}}}
    ])");
    const auto reflection = ShaderReflection::parse(metadataWithBlock(block));
    ASSERT_TRUE(reflection);
    ASSERT_EQ(reflection->uniforms.size(), 1);
    EXPECT_EQ(reflection->uniforms.front().size, 144u);
    EXPECT_TRUE(reflection->resourceTables.empty());
}

TEST(ShaderReflection, OwnsEntryPointsAndPreservesVertexInputLocations) {
    Json metadata{
        {"entryPoints", Json::array(
                            {vertexEntryPoint(),
                             {{"name", "fragmentMain"}, {"stage", "fragment"}}}
                        )}
    };
    const auto reflection = ShaderReflection::parse(metadata);
    ASSERT_TRUE(reflection);
    metadata["entryPoints"][0]["name"] = "changed";

    ASSERT_EQ(reflection->entryPoints.size(), 2);
    EXPECT_EQ(
        reflection->entryPoints.at(sl::ShaderStage::vertex), "vertexMain"
    );
    EXPECT_EQ(
        reflection->entryPoints.at(sl::ShaderStage::fragment), "fragmentMain"
    );
    ASSERT_TRUE(reflection->vertexInputs);
    EXPECT_EQ(
        *reflection->vertexInputs,
        (sl::ShaderVertexInputs{
            {7, sl::ValueType::f32_3x1}, {2, sl::ValueType::f32_4x1}
        })
    );
}

TEST(ShaderReflection, RejectsMultipleEntryPointsForOneStage) {
    auto otherVertex = vertexEntryPoint();
    otherVertex["name"] = "otherVertex";
    expectInvalid(
        {{"entryPoints", Json::array({vertexEntryPoint(), otherVertex})}}
    );
}

TEST(ShaderReflection, AllowsMissingOptionalGlobalsAndUnknownFields) {
    for (auto metadata :
         {Json{{"entryPoints", Json::array()}},
          Json{{"entryPoints", Json::array()}, {"globalScope", Json::object()}},
          Json{
              {"entryPoints", Json::array()},
              {"globalScope", {{"parameters", Json::array()}}}
          }}) {
        metadata["unparsedField"] = {{"value", "ignored"}};
        const auto reflection = ShaderReflection::parse(metadata);
        ASSERT_TRUE(reflection);
        EXPECT_TRUE(reflection->entryPoints.empty());
        EXPECT_FALSE(reflection->vertexInputs);
        EXPECT_TRUE(reflection->uniforms.empty());
        EXPECT_TRUE(reflection->resourceTables.empty());
    }
}

TEST(ShaderReflection, RejectsInvalidAndDuplicateVertexLocations) {
    for (const auto& location :
         {Json(-1), Json(0.5), Json(true), Json("0"),
          Json(sl::maxVertexAttributes),
          Json(std::numeric_limits<sl::u64>::max())}) {
        auto entry = vertexEntryPoint();
        entry["parameters"][0]["binding"]["index"] = location;
        expectInvalid({{"entryPoints", Json::array({entry})}});
    }
    auto entry = vertexEntryPoint();
    entry["parameters"][0]["binding"].erase("index");
    expectInvalid({{"entryPoints", Json::array({entry})}});
    entry = vertexEntryPoint();
    entry["parameters"][1]["binding"]["index"] = 7;
    expectInvalid({{"entryPoints", Json::array({entry})}});
}

TEST(ShaderReflection, AcceptsPackedFloatVectorsAndRejectsOtherVertexTypes) {
    const sl::ValueType formats[]{
        sl::ValueType::f32_2x1, sl::ValueType::f32_3x1, sl::ValueType::f32_4x1
    };
    for (sl::u32 count = 2; count <= 4; ++count) {
        auto entry = vertexEntryPoint();
        entry["parameters"].erase(1);
        entry["parameters"][0]["type"]["elementCount"] = count;
        const auto reflection =
            ShaderReflection::parse({{"entryPoints", Json::array({entry})}});
        ASSERT_TRUE(reflection);
        ASSERT_TRUE(reflection->vertexInputs);
        EXPECT_EQ(
            *reflection->vertexInputs,
            (sl::ShaderVertexInputs{{7, formats[count - 2]}})
        );
    }
    for (auto count : {0, 1, 5}) {
        auto entry = vertexEntryPoint();
        entry["parameters"][0]["type"]["elementCount"] = count;
        expectInvalid({{"entryPoints", Json::array({entry})}});
    }
    auto entry = vertexEntryPoint();
    entry["parameters"][0]["type"]["elementType"]["scalarType"] = "uint32";
    expectInvalid({{"entryPoints", Json::array({entry})}});
}

TEST(ShaderReflection, ReadsUniformAndMetalResourceLayouts) {
    auto metadata = metadataWithBlock(resourceBlock());
    metadata["globalScope"]["parameters"].push_back(uniformBlock());
    const auto reflection = ShaderReflection::parse(metadata);
    ASSERT_TRUE(reflection);
    ASSERT_EQ(reflection->uniforms.size(), 1);
    const auto& uniform = reflection->uniforms.front();
    EXPECT_EQ(uniform.name, "draw");
    EXPECT_EQ(uniform.binding, 1);
    EXPECT_EQ(uniform.size, 16);

    ASSERT_EQ(reflection->resourceTables.size(), 1);
    const auto& table = reflection->resourceTables.front();
    EXPECT_EQ(table.name, "resources");
    EXPECT_EQ(table.binding, 0);
    EXPECT_EQ(table.size, 1024);
    ASSERT_EQ(table.arrays.size(), 2);
    EXPECT_EQ(table.arrays[0].kind, sl::ShaderResourceKind::colorTexture);
    EXPECT_EQ(table.arrays[0].count, 64);
    EXPECT_EQ(table.arrays[0].offset, 0);
    EXPECT_EQ(table.arrays[0].stride, 8);
    EXPECT_EQ(table.arrays[0].binding, 0);
    EXPECT_EQ(table.arrays[1].kind, sl::ShaderResourceKind::sampler);
    EXPECT_EQ(table.arrays[1].count, 64);
    EXPECT_EQ(table.arrays[1].offset, 512);
    EXPECT_EQ(table.arrays[1].stride, 8);
    EXPECT_EQ(table.arrays[1].binding, 0);
}

TEST(ShaderReflection, PreservesSpirvDescriptorBindingsWithoutMetalByteLayout) {
    auto block = resourceBlock();
    block["binding"]["index"] = 3;
    auto& element = block["type"]["elementVarLayout"]["type"];
    element["sizes"] =
        Json::array({{{"kind", "descriptorTableSlot"}, {"value", 2}}});
    for (size_t i = 0; i < element["fields"].size(); ++i) {
        auto& field = element["fields"][i];
        field["binding"] = {{"index", i + 4}};
        field["type"].erase("uniformStride");
    }
    const auto reflection = ShaderReflection::parse(metadataWithBlock(block));
    ASSERT_TRUE(reflection);
    ASSERT_EQ(reflection->resourceTables.size(), 1);
    const auto& table = reflection->resourceTables.front();
    EXPECT_EQ(table.binding, 3);
    EXPECT_EQ(table.size, 0);
    ASSERT_EQ(table.arrays.size(), 2);
    EXPECT_EQ(table.arrays[0].binding, 4);
    EXPECT_EQ(table.arrays[1].binding, 5);
    for (const auto& array : table.arrays) {
        EXPECT_EQ(array.offset, 0);
        EXPECT_EQ(array.stride, 0);
    }
}

TEST(ShaderReflection, IdentifiesAnnotatedDepthTextureArrays) {
    auto block = resourceBlock();
    auto& layout = block["type"]["elementVarLayout"]["type"];
    auto& fields = layout["fields"];
    const Json depthAttribute{
        {"name", "SampledDepth"}, {"arguments", Json::array()}
    };
    Json depth = fields.front();
    depth["name"] = "shadowMaps";
    depth["binding"]["offset"] = 1024;
    depth["type"]["elementCount"] = 2;
    depth["type"]["elementType"]["resultType"] = {
        {"kind", "scalar"}, {"scalarType", "float32"}
    };
    depth["userAttribs"] = Json::array({depthAttribute});
    fields.push_back(depth);
    Json cube = depth;
    cube["name"] = "shadowCubes";
    cube["binding"]["offset"] = 1040;
    cube["type"]["elementType"]["baseShape"] = "textureCube";
    fields.push_back(cube);
    layout["sizes"][0]["value"] = 1056;

    const auto reflection = ShaderReflection::parse(metadataWithBlock(block));
    ASSERT_TRUE(reflection);
    ASSERT_EQ(reflection->resourceTables.size(), 1);
    const auto& arrays = reflection->resourceTables.front().arrays;
    ASSERT_EQ(arrays.size(), 4);
    EXPECT_EQ(arrays[0].kind, sl::ShaderResourceKind::colorTexture);
    EXPECT_EQ(arrays[1].kind, sl::ShaderResourceKind::sampler);
    EXPECT_EQ(arrays[2].kind, sl::ShaderResourceKind::depthTexture);
    EXPECT_EQ(arrays[2].offset, 1024);
    EXPECT_EQ(arrays[2].count, 2);
    EXPECT_EQ(arrays[3].kind, sl::ShaderResourceKind::depthCube);
    EXPECT_EQ(arrays[3].offset, 1040);
    EXPECT_EQ(arrays[3].count, 2);

    auto& cubeField = fields.back();
    cubeField.erase("userAttribs");
    expectInvalid(metadataWithBlock(block));
    cubeField = cube;

    auto& cubeType = cubeField["type"]["elementType"];
    for (auto flag : {"array", "multisample"}) {
        cubeType[flag] = true;
        expectInvalid(metadataWithBlock(block));
        cubeType.erase(flag);
    }
    cubeType["access"] = "readWrite";
    expectInvalid(metadataWithBlock(block));
    cubeType.erase("access");
    cubeType["resultType"]["kind"] = "vector";
    expectInvalid(metadataWithBlock(block));
    cubeField = cube;

    fields[1]["userAttribs"] = Json::array({depthAttribute});
    expectInvalid(metadataWithBlock(block));
}

TEST(ShaderReflection, IdentifiesReadOnlyFloat4ColorCubeArrays) {
    auto block = resourceBlock();
    auto& type = block["type"]["elementVarLayout"]["type"]["fields"][0]["type"]
                      ["elementType"];
    type["baseShape"] = "textureCube";
    type["resultType"] = {
        {"kind", "vector"},
        {"elementCount", 4},
        {"elementType", {{"kind", "scalar"}, {"scalarType", "float32"}}},
    };

    const auto reflection = ShaderReflection::parse(metadataWithBlock(block));
    ASSERT_TRUE(reflection) << reflection.error().message();
    const auto& arrays = reflection->resourceTables.front().arrays;
    ASSERT_EQ(arrays.size(), 2);
    EXPECT_EQ(arrays.front().kind, sl::ShaderResourceKind::colorCube);
    EXPECT_EQ(arrays.front().count, 64);
    EXPECT_EQ(arrays.back().kind, sl::ShaderResourceKind::sampler);

    type["resultType"]["elementType"]["scalarType"] = "uint32";
    expectInvalid(metadataWithBlock(block));
    type["resultType"]["elementType"]["scalarType"] = "float32";
    type["access"] = "readWrite";
    expectInvalid(metadataWithBlock(block));
}

TEST(ShaderReflection, RejectsMalformedDocumentsAndOptionalGlobalFields) {
    for (const auto& metadata :
         {Json{}, Json::array(), Json(42), Json::object(),
          Json{{"entryPoints", Json::object()}},
          Json{{"entryPoints", Json::array({nullptr})}}}) {
        expectInvalid(metadata);
    }
    for (const auto& invalid :
         {Json{}, Json::array(), Json(42), Json("wrong")}) {
        expectInvalid(
            {{"entryPoints", Json::array()}, {"globalScope", invalid}}
        );
    }
}

TEST(ShaderReflection, RejectsMalformedGlobalParameterContainers) {
    for (const auto& invalid :
         {Json{}, Json::object(), Json(42), Json("wrong")}) {
        expectInvalid(
            {{"entryPoints", Json::array()},
             {"globalScope", {{"parameters", invalid}}}}
        );
    }
    for (const auto& field : {"sizes", "fields"}) {
        auto block = uniformBlock();
        block["type"]["elementVarLayout"]["type"][field] = Json::object();
        expectInvalid(metadataWithBlock(block));
    }
}

TEST(ShaderReflection, RejectsMalformedEntryPointsAndVertexInputs) {
    for (auto entry :
         {Json{{"name", "vertexMain"}},
          Json{{"name", ""}, {"stage", "fragment"}},
          Json{{"name", 42}, {"stage", "fragment"}},
          Json{{"name", "main"}, {"stage", "unknown"}},
          Json{{"name", "main"}, {"stage", Json::array()}},
          Json{{"name", "main"}, {"stage", "vertex"}}}) {
        expectInvalid({{"entryPoints", Json::array({entry})}});
    }
    for (const auto& parameter :
         {Json{}, Json(42), Json{{"binding", nullptr}},
          Json{{"binding", Json::object()}, {"type", Json::object()}}}) {
        auto entry = vertexEntryPoint();
        entry["parameters"] = Json::array({parameter});
        expectInvalid({{"entryPoints", Json::array({entry})}});
    }
    for (const auto& value :
         {Json(-1), Json(3.5), Json(true), Json("3"),
          Json(std::numeric_limits<sl::u64>::max())}) {
        auto entry = vertexEntryPoint();
        entry["parameters"][0]["type"]["elementCount"] = value;
        expectInvalid({{"entryPoints", Json::array({entry})}});
    }
}

TEST(ShaderReflection, ValidatesBlockNamesKindsAndSizes) {
    for (const auto& field : {"name", "binding", "type"}) {
        auto block = uniformBlock();
        block.erase(field);
        expectInvalid(metadataWithBlock(block));
    }
    auto block = uniformBlock();
    block["name"] = "";
    expectInvalid(metadataWithBlock(block));
    block = uniformBlock();
    block["type"]["kind"] = "unsupported";
    expectInvalid(metadataWithBlock(block));
    block = uniformBlock();
    block["type"]["elementVarLayout"]["type"]["sizes"][0]["value"] = 0;
    expectInvalid(metadataWithBlock(block));

    auto metadata = metadataWithBlock(resourceBlock());
    block = uniformBlock();
    block["name"] = "resources";
    metadata["globalScope"]["parameters"].push_back(block);
    expectInvalid(metadata);
}

TEST(ShaderReflection, ChecksNumericRangesWithoutTruncatingOrWrapping) {
    for (const auto& value :
         {Json(-1), Json(1.5), Json(true), Json("1"),
          Json(sl::u64(std::numeric_limits<sl::u32>::max()) + 1),
          Json(std::numeric_limits<sl::u64>::max())}) {
        auto block = uniformBlock();
        block["binding"]["index"] = value;
        expectInvalid(metadataWithBlock(block));
        block = uniformBlock();
        block["type"]["elementVarLayout"]["type"]["sizes"][0]["value"] = value;
        expectInvalid(metadataWithBlock(block));
        for (const auto& path :
             {"/binding/offset", "/binding/index", "/type/uniformStride",
              "/type/elementCount"}) {
            block = resourceBlock();
            auto& field =
                block["type"]["elementVarLayout"]["type"]["fields"][0];
            field[Json::json_pointer{path}] = value;
            expectInvalid(metadataWithBlock(block));
        }
    }

    auto block = uniformBlock();
    block["binding"]["index"] = std::numeric_limits<sl::u32>::max();
    block["type"]["elementVarLayout"]["type"]["sizes"][0]["value"] =
        std::numeric_limits<sl::u32>::max();
    const auto reflection = ShaderReflection::parse(metadataWithBlock(block));
    ASSERT_TRUE(reflection);
    ASSERT_EQ(reflection->uniforms.size(), 1);
    EXPECT_EQ(
        reflection->uniforms[0].binding, std::numeric_limits<sl::u32>::max()
    );
    EXPECT_EQ(
        reflection->uniforms[0].size, std::numeric_limits<sl::u32>::max()
    );
}

TEST(ShaderReflection, RejectsUnsupportedAndMixedResourceArrays) {
    for (auto count : {0u, sl::resourceTableCapacity + 1}) {
        auto block = resourceBlock();
        block["type"]["elementVarLayout"]["type"]["fields"][0]["type"]
             ["elementCount"] = count;
        expectInvalid(metadataWithBlock(block));
    }
    for (const auto& resource :
         {Json{{"kind", "scalar"}},
          Json{{"kind", "resource"}, {"baseShape", "textureCube"}},
          Json{
              {"kind", "resource"},
              {"baseShape", "texture2D"},
              {"access", "readWrite"}
          }}) {
        auto block = resourceBlock();
        block["type"]["elementVarLayout"]["type"]["fields"][0]["type"]
             ["elementType"] = resource;
        expectInvalid(metadataWithBlock(block));
    }
    auto block = resourceBlock();
    block["type"]["elementVarLayout"]["type"]["fields"][1]["type"]["kind"] =
        "scalar";
    expectInvalid(metadataWithBlock(block));
}

}  // namespace
