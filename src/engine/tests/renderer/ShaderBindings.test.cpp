#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <kcore/Functional.hh>
#include <string_view>

#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/Renderer.hh"

namespace {

TEST(ShaderResourceDependencies, MergesInPlaceAndHandlesSelfMerge) {
    sl::ShaderResourceDependencies resources{
        .textures = {{3, 1}, {3, 1}}, .samplers = {{4, 1}, {4, 1}}
    };
    const sl::ShaderResourceDependencies source{
        .textures = {{3, 1}, {3, 2}}, .samplers = {{4, 1}, {4, 2}}
    };
    resources.mergeWith(source);
    resources.mergeWith(resources);
    EXPECT_EQ(
        resources.textures, (std::vector<sl::TextureHandle>{{3, 1}, {3, 2}})
    );
    EXPECT_EQ(
        resources.samplers, (std::vector<sl::SamplerHandle>{{4, 1}, {4, 2}})
    );
    EXPECT_EQ(
        source.textures, (std::vector<sl::TextureHandle>{{3, 1}, {3, 2}})
    );
    EXPECT_EQ(
        source.samplers, (std::vector<sl::SamplerHandle>{{4, 1}, {4, 2}})
    );
}

TEST(ShaderParameters, OwnsColumnMajorMatrixCopy) {
    auto matrix =
        glm::translate(sl::Mat4f{1.0f}, sl::Vec3f{0.25f, -0.5f, 0.75f});
    const auto block = sl::ShaderParameterBlock::fromValue("transform", matrix);
    matrix = sl::Mat4f{0.0f};

    std::array<sl::f32, 16> values;
    ASSERT_EQ(block.bytes.size(), sizeof(values));
    std::memcpy(values.data(), block.bytes.data(), sizeof(values));
    EXPECT_EQ(block.name, "transform");
    EXPECT_FLOAT_EQ(values[0], 1.0f);
    EXPECT_FLOAT_EQ(values[12], 0.25f);
    EXPECT_FLOAT_EQ(values[13], -0.5f);
    EXPECT_FLOAT_EQ(values[14], 0.75f);
    EXPECT_FLOAT_EQ(values[15], 1.0f);
}

// Keep one frame pending so destruction must handle both CPU and GPU lifetime.

// Exercise the public file-loading boundary with independent reflection
// fixtures.
TEST(ShaderReflection, ReadsTablesAndUniformsAndRejectsMalformedLayouts) {
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("starlight-reflection-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()
         ));
    std::filesystem::create_directory(directory);
    kc::DeferCall cleanup{[&] { std::filesystem::remove_all(directory); }};
    const auto shader = directory / "shader.bin";
    const kc::Path shaderPath{shader.string()};
    const auto missingShader =
        sl::ShaderLoader::loadShaderDescription(shaderPath);
    ASSERT_FALSE(missingShader);
    EXPECT_EQ(missingShader.error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(
        missingShader.error().message(),
        "Shader file not found: " + shaderPath.str()
    );

    const std::array<char, 4> binary{'S', '\0', 'L', '\xFF'};
    std::ofstream(shader, std::ios::binary).write(binary.data(), binary.size());
    const auto missingMetadata =
        sl::ShaderLoader::loadShaderDescription(shaderPath);
    ASSERT_FALSE(missingMetadata);
    EXPECT_EQ(missingMetadata.error().code(), kc::ErrorCode::fileNotFound);
    EXPECT_EQ(
        missingMetadata.error().message(),
        "Shader metadata file not found: " + shaderPath.str() + ".json"
    );

    const auto metadata = shader.string() + ".json";
    const auto load = [&](const char* layout) {
        std::ofstream(metadata) << layout;
        return sl::ShaderLoader::loadShaderDescription(
            kc::Path{shader.string()}
        );
    };
    const auto invalidJson = load("{");
    ASSERT_FALSE(invalidJson);
    EXPECT_EQ(invalidJson.error().code(), kc::ErrorCode::jsonParsingError);

    auto description = load(R"({"entryPoints":[],"globalScope":{"parameters":[
        {"name":"resources","binding":{"index":0},"type":{"kind":"parameterBlock","elementVarLayout":{"type":{
            "sizes":[{"kind":"uniform","value":512}],"fields":[
            {"binding":{"offset":0},"type":{"kind":"array","elementCount":64,"uniformStride":8,"elementType":{"kind":"resource","baseShape":"texture2D"}}}
        ]}}}},
        {"name":"draw","binding":{"index":1},"type":{"kind":"constantBuffer","elementVarLayout":{"type":{"sizes":[{"kind":"uniform","value":16}],"fields":[]}}}}
    ]}})");
    ASSERT_TRUE(description) << description.error().message();
    EXPECT_EQ(description->byteCode, (sl::Bytes{'S', 0, 'L', 255}));
    ASSERT_EQ(description->resourceTables.size(), 1);
    EXPECT_EQ(description->resourceTables[0].arrays[0].count, 64);
    EXPECT_EQ(description->resourceTables[0].arrays[0].stride, 8);
    EXPECT_EQ(description->uniforms[0].size, 16);
    auto spirv = load(R"({"entryPoints":[],"globalScope":{"parameters":[
        {"name":"resources","binding":{"kind":"subElementRegisterSpace","index":1},"type":{"kind":"parameterBlock","elementVarLayout":{"type":{
            "sizes":[{"kind":"descriptorTableSlot","value":2}],"fields":[
            {"binding":{"index":0},"type":{"kind":"array","elementCount":64,"elementType":{"kind":"resource","baseShape":"texture2D"}}},
            {"binding":{"index":1},"type":{"kind":"array","elementCount":64,"elementType":{"kind":"samplerState"}}}
        ]}}}}
    ]}})");
    ASSERT_TRUE(spirv) << spirv.error().message();
    EXPECT_EQ(spirv->resourceTables[0].binding, 1);
    EXPECT_EQ(spirv->resourceTables[0].arrays[1].binding, 1);
    EXPECT_EQ(
        spirv->resourceTables[0].arrays[1].kind, sl::ShaderResourceKind::sampler
    );
    EXPECT_FALSE(load(
        R"({"entryPoints":[],"globalScope":{"parameters":[{"name":"broken","binding":{"index":0},"type":{"kind":"parameterBlock"}}]}})"
    ));
    EXPECT_FALSE(load(
        R"({"entryPoints":[],"globalScope":{"parameters":[{"name":"negative","binding":{"index":-1},"type":{"kind":"constantBuffer"}}]}})"
    ));
}

}  // namespace
