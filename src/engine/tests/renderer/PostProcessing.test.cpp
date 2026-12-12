#include <gtest/gtest.h>

#include <array>
#include <limits>

#include "starlight/renderer/postprocess/Bloom.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"

namespace {

TEST(Bloom, AppendsFiltersAfterExistingFrameTargetsAndDraws) {
    using namespace sl;
    constexpr BloomFilterShaders shaders{.extract = {1, 1}, .blur = {2, 1}};
    constexpr PrimitiveHandle triangle{3, 1};
    constexpr size_t sceneDrawCount = 5;
    constexpr FrameColorId source{1};
    constexpr ShaderHandle sceneShader{4, 1};
    FramePlan frame{
        .passes = {{
            .description =
                {
                    .colorAttachments =
                        {{.target = source, .loadOp = LoadOp::clear}},
                },
            .drawLists =
                {{.draws = std::make_shared<const DrawGroupList>(
                      std::vector<DrawGroup>(
                          sceneDrawCount, DrawGroup{.shader = sceneShader}
                      )
                  )}},
        }},
        .colorTextures = {
            {.width = 64, .height = 64}, {.width = 9, .height = 7}
        },
    };

    Bloom::Inputs inputs{
        .source = {2}, .fullscreenTriangle = triangle, .shaders = shaders
    };
    const auto missing = Bloom::append(frame, inputs);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().message(), "Undeclared bloom source");
    ASSERT_EQ(frame.colorTextures.size(), 2);
    const auto sceneDraws = frame.passes.front().drawLists.front().draws;
    ASSERT_EQ(frame.passes.size(), 1);

    inputs.source = source;
    const auto bloom = Bloom::append(frame, inputs);
    ASSERT_TRUE(bloom) << bloom.error().message();
    EXPECT_EQ(*bloom, FrameColorId{4});
    ASSERT_EQ(frame.colorTextures.size(), 5);
    ASSERT_EQ(frame.passes.size(), 4);
    EXPECT_EQ(frame.passes.front().drawLists.front().draws, sceneDraws);
    const std::array expectedShaders{
        shaders.extract, shaders.blur, shaders.blur
    };
    for (size_t i = 0; i < expectedShaders.size(); ++i) {
        const auto& pass = frame.passes[i + 1];
        const auto& outputs = pass.description.colorAttachments;
        ASSERT_EQ(outputs.size(), 1);
        const auto* output = std::get_if<FrameColorId>(&outputs.front().target);
        ASSERT_NE(output, nullptr);
        ASSERT_EQ(*output, FrameColorId{2 + i});
        EXPECT_EQ(
            frame.colorTextures[output->value],
            (ColorTextureDescription{.width = 5, .height = 4})
        );
        const auto& reads = pass.description.frameColorReads;
        ASSERT_EQ(reads.size(), 1);
        EXPECT_EQ(reads.front().id, FrameColorId{1 + i});
        ASSERT_EQ(pass.drawLists.size(), 1);
        const auto& draws = pass.drawLists.front().draws->groups;
        ASSERT_EQ(draws.size(), 1);
        const auto& item = draws.front();
        EXPECT_EQ(item.shader, expectedShaders[i]);
        ASSERT_EQ(item.primitives.size(), 1);
        EXPECT_EQ(item.primitives.front().primitive, triangle);
    }
    EXPECT_TRUE(frame.passes[1]
                    .drawLists.front()
                    .draws->groups.front()
                    .parameters.empty());
    const std::array blurAxes{Vec4i{1, 0, 0, 0}, Vec4i{0, 1, 0, 0}};
    for (size_t i = 0; i < blurAxes.size(); ++i) {
        const auto& parameters = frame.passes[2 + i]
                                     .drawLists.front()
                                     .draws->groups.front()
                                     .parameters;
        const auto axis =
            ShaderParameterBlock::fromValue("bloomAxis", blurAxes[i]);
        ASSERT_EQ(parameters.size(), 1);
        EXPECT_EQ(parameters.front().name, axis.name);
        EXPECT_EQ(parameters.front().bytes, axis.bytes);
    }
}

TEST(ToneMapping, ValidatesExposureBeforeAppendingTheDraw) {
    using namespace sl;
    constexpr auto belowRange = 1.0f / 32.0f;
    constexpr FrameColorId sceneColor{0};
    constexpr ShaderHandle sceneShader{3};
    constexpr u64 sceneDrawCount = 4;
    constexpr ToneMapping::Inputs inputs{
        .destination = {0}, .sceneColor = sceneColor, .bloomColor = sceneColor
    };
    FramePlan scene{
        .passes = {{
            .description =
                {
                    .colorAttachments =
                        {{.target = sceneColor, .loadOp = LoadOp::clear}},
                },
            .drawLists =
                {{.draws = std::make_shared<const DrawGroupList>(
                      std::vector<DrawGroup>(
                          sceneDrawCount, DrawGroup{.shader = sceneShader}
                      )
                  )}},
        }},
        .colorTextures = {{.width = 13, .height = 8}},
    };
    const auto sceneDraws = scene.passes.front().drawLists.front().draws;
    for (const auto exposure :
         {belowRange, -1.0f, 0.0f, 17.0f, std::numeric_limits<f32>::infinity(),
          std::numeric_limits<f32>::quiet_NaN()}) {
        const auto r =
            ToneMapping::append(scene, inputs, {.exposure = exposure});
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        ASSERT_EQ(scene.passes.size(), 1);
        EXPECT_EQ(scene.passes.front().drawLists.front().draws, sceneDraws);
    }

    for (const auto exposure : {1.0f / 16.0f, 1.0f, 16.0f}) {
        auto frame = scene;
        const auto r = ToneMapping::append(
            frame, inputs,
            {.shader = {5}, .fullscreenTriangle = {7}, .exposure = exposure}
        );
        ASSERT_TRUE(r) << r.error().message();
        ASSERT_EQ(frame.passes.size(), 2);
        EXPECT_EQ(frame.passes.front().drawLists.front().draws, sceneDraws);
        const auto& pass = frame.passes.back();
        ASSERT_EQ(pass.drawLists.size(), 1);
        const auto& draws = pass.drawLists.front().draws->groups;
        ASSERT_EQ(draws.size(), 1);
        EXPECT_EQ(pass.drawLists.front().depth, DepthState{});
        ASSERT_EQ(pass.description.frameColorReads.size(), 2);
        EXPECT_EQ(pass.description.frameColorReads.front().id, sceneColor);
        EXPECT_EQ(pass.description.frameColorReads.back().id, sceneColor);
        const auto& item = draws.front();
        EXPECT_EQ(item.shader, ShaderHandle{5});
        ASSERT_EQ(item.primitives.size(), 1);
        EXPECT_EQ(item.primitives.front().primitive, PrimitiveHandle{7});
        ASSERT_EQ(item.parameters.size(), 1);
        const auto expected = ShaderParameterBlock::fromValue(
            "toneMapping", Vec4f{exposure, 0.f, 0.f, 0.f}
        );
        EXPECT_EQ(item.parameters.front().bytes, expected.bytes);
    }
}

}  // namespace
