#include "RenderSettings.hh"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>

#include "RenderSettingsFixture.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/core/Shader.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"
#include "starlight/renderer/frame/RenderPath.hh"
#include "starlight/renderer/frame/RenderRequest.hh"
#include "starlight/renderer/lighting/DirectionalLight.hh"
#include "starlight/renderer/lighting/PointLight.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"
#include "viewport/ViewportCamera.hh"

namespace sl::editor {
namespace {

TEST(RenderSettings, MissingGizmoLeavesSceneRenderingAvailable) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources(
        test::RenderSettingsFixture::BloomShaderFiles::complete,
        test::RenderSettingsFixture::GizmoShaderFile::missing
    );
    ASSERT_TRUE(resources);
    EXPECT_FALSE(resources->hasGizmo());
    EXPECT_TRUE(resources->path());
}

TEST(RenderSettings, ValidatesInactiveSettingsAndAcceptsEndpoints) {
    RenderSettings settings{
        .hdrEnabled = false,
        .exposure = 0.0625f,
        .bloomStrength = 0.0f,
        .shadowsEnabled = false,
        .casterReach = 0.0f,
        .pointReceiverBias = 0.0f
    };
    EXPECT_TRUE(settings.validate());
    settings.exposure = 16.0f;
    settings.bloomStrength = 1.0f;
    EXPECT_TRUE(settings.validate());

    for (const auto& invalid :
         {RenderSettings{.hdrEnabled = false, .exposure = 0.01f},
          RenderSettings{.exposure = std::numeric_limits<f32>::infinity()},
          RenderSettings{.bloomStrength = 1.1f},
          RenderSettings{.shadowsEnabled = false, .directionalResolution = 64},
          RenderSettings{.shadowDistance = 0.0f},
          RenderSettings{.shadowDistance = 0.0001f},
          RenderSettings{.casterReach = -1.0f},
          RenderSettings{.pointResolution = 2048},
          RenderSettings{.pointReceiverBias = -0.01f},
          RenderSettings{
              .pointReceiverBias = std::numeric_limits<f32>::quiet_NaN()
          }}) {
        const auto result = invalid.validate();
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
    }
}

void expectToneMappingParameters(const FramePlan& frame, Vec4f expected) {
    ASSERT_FALSE(frame.passes.empty());
    const auto& lists = frame.passes.back().drawLists;
    ASSERT_FALSE(lists.empty());
    ASSERT_TRUE(lists.front().draws);
    const auto& groups = lists.front().draws->groups;
    ASSERT_FALSE(groups.empty());
    const auto& parameters = groups.front().parameters;
    ASSERT_FALSE(parameters.empty());
    const auto& block = parameters.front();
    EXPECT_EQ(block.name, "toneMapping");
    EXPECT_EQ(
        block.bytes,
        ShaderParameterBlock::fromValue("toneMapping", expected).bytes
    );
}

TEST(RenderSettings, CapturesIndependentPathsAndReusesAssets) {
    test::RenderSettingsFixture fixture;
    {
        auto resources = fixture.makeResources();
        ASSERT_TRUE(resources) << resources.error().message();
        EXPECT_TRUE(resources->bloomDiagnostic().empty());
        const auto original = resources->path();
        auto settings = resources->settings();
        settings.exposure = 2.0f;
        settings.bloomEnabled = true;
        settings.bloomStrength = 0.5f;
        ASSERT_TRUE(resources->apply(settings));
        const auto bloom = resources->path();
        EXPECT_NE(original, bloom);

        settings.hdrEnabled = false;
        ASSERT_TRUE(resources->apply(settings));
        const auto direct = resources->path();
        const RenderRequest request{
            .views = {{.target = {0}, .drawableSize = {80, 60}}}
        };
        const auto oldFrame = original->prepare(request, {});
        const auto bloomFrame = bloom->prepare(request, {});
        const auto directFrame = direct->prepare(request, {});
        ASSERT_TRUE(oldFrame && bloomFrame && directFrame);
        EXPECT_EQ(oldFrame->passes.size(), 2u);
        EXPECT_EQ(bloomFrame->passes.size(), 5u);
        EXPECT_EQ(directFrame->passes.size(), 1u);
        expectToneMappingParameters(*oldFrame, Vec4f{0.85f, 0, 0, 0});
        expectToneMappingParameters(*bloomFrame, Vec4f{2, 0.5f, 0, 0});

        auto invalid = settings;
        invalid.exposure = -1.0f;
        EXPECT_FALSE(resources->apply(invalid));
        EXPECT_EQ(resources->settings(), settings);
        EXPECT_EQ(resources->path(), direct);
        settings.hdrEnabled = true;
        ASSERT_TRUE(resources->apply(settings));
        const auto restored = resources->path()->prepare(request, {});
        ASSERT_TRUE(restored);
        expectToneMappingParameters(*restored, Vec4f{2, 0.5f, 0, 0});
        EXPECT_EQ(fixture.renderer.shaderCount(), 8u);
        EXPECT_EQ(fixture.renderer.primitiveCount(), 2u);
        EXPECT_EQ(fixture.renderer.samplerCount(), 1u);
    }
    ASSERT_TRUE(fixture.assets.waitForPending());
    EXPECT_EQ(fixture.renderer.shaderCount(), 0u);
    EXPECT_EQ(fixture.renderer.primitiveCount(), 0u);
    EXPECT_EQ(fixture.renderer.samplerCount(), 0u);
}

TEST(RenderSettings, PreparesShadowMapsWithAcceptedCoverageAndBias) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources();
    ASSERT_TRUE(resources);
    auto model = fixture.assets.loadShader(test::testModelShader);
    auto receiver = fixture.assets.loadShader(
        "shaders/metallic_roughness_shadowed.metallib"
    );
    auto caster = fixture.assets.loadShader("shaders/shadow_caster.metallib");
    ASSERT_TRUE(model && receiver && caster);
    const auto modelHandle = model->handle();
    const auto receiverHandle = receiver->handle();
    const auto casterHandle = caster->handle();
    ASSERT_TRUE(modelHandle && receiverHandle && casterHandle);

    const ShaderDescription modelProgram{};
    const ShaderDescription casterProgram{
        .entryPoints = {{ShaderStage::vertex, "vertexMain"}},
        .uniforms = {
            {0, sizeof(TransformParameters), "transform"},
            {1, sizeof(Mat4f), "shadowView"}
        }
    };
    const ShaderDescription receiverProgram{
        .entryPoints =
            {{ShaderStage::vertex, "vertexMain"},
             {ShaderStage::fragment, "fragmentMain"}},
        .uniforms =
            {{0, ForwardDirectionalLightParameters::capacity * sizeof(Mat4f),
              "directionalShadowViews"},
             {1,
              ForwardDirectionalLightParameters::capacity *
                  sizeof(FrameDepthTextureIndex),
              "directionalShadowDepths"},
             {2, sizeof(ForwardPointLightParameters), "forwardPointLight"},
             {3, sizeof(PointShadowParameters), "pointShadowParameters"},
             {4,
              ForwardPointLightParameters::capacity *
                  sizeof(FrameDepthTextureIndex),
              "pointShadowDepths"}},
        .resourceTables = {
            {.arrays = {
                 {.kind = ShaderResourceKind::depthTexture,
                  .count = resourceTableCapacity},
                 {.kind = ShaderResourceKind::depthCube,
                  .count = resourceTableCapacity},
                 {.kind = ShaderResourceKind::sampler,
                  .count = resourceTableCapacity}
             }}
        }
    };

    const auto camera = ViewportCamera{}.camera().matrices(1.0f);
    ASSERT_TRUE(camera);
    const RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = {1}}},
                   .shader = *modelHandle,
                   .parameters = {ShaderParameterBlock::fromValue(
                       "transform", TransformParameters{}
                   )},
                   .castsShadows = true}},
             .directionalLights = {std::make_shared<const DirectionalLight>()},
             .pointLights = {PointLight{.range = 4.0f}}},
        .views = {{.target = {0}, .camera = *camera, .drawableSize = {80, 60}}}
    };
    const RenderPath::PrepareContext context{
        .lookupShader = [&](ShaderHandle handle) {
            if (handle == *modelHandle) {
                return &modelProgram;
            }
            if (handle == *casterHandle) {
                return &casterProgram;
            }
            return handle == *receiverHandle ? &receiverProgram : nullptr;
        }
    };
    const auto prepare = [&] {
        return resources->path()->prepare(request, context);
    };
    auto settings = resources->settings();
    settings.hdrEnabled = false;
    ASSERT_TRUE(resources->apply(settings));
    const auto original = prepare();
    ASSERT_TRUE(original) << original.error().message();
    ASSERT_EQ(original->depthTextures.size(), 2u);
    EXPECT_EQ(original->depthTextures[0].width, 512u);
    EXPECT_EQ(original->depthTextures[1].width, 2048u);
    ASSERT_EQ(original->passes.size(), 8u);

    settings.directionalResolution = 512;
    settings.pointResolution = 256;
    settings.shadowDistance = 6.0f;
    settings.casterReach = 2.0f;
    settings.pointReceiverBias = 0.002f;
    ASSERT_TRUE(resources->apply(settings));
    const auto edited = prepare();
    ASSERT_TRUE(edited) << edited.error().message();
    ASSERT_EQ(edited->depthTextures.size(), 2u);
    EXPECT_EQ(edited->depthTextures[0].width, 256u);
    EXPECT_EQ(edited->depthTextures[0].shape, TextureShape::cube);
    EXPECT_EQ(edited->depthTextures[1].width, 512u);
    ASSERT_EQ(edited->passes.size(), 8u);
    ASSERT_FALSE(original->passes[6].parameters.empty());
    ASSERT_FALSE(edited->passes[6].parameters.empty());
    EXPECT_NE(
        original->passes[6].parameters.front().bytes,
        edited->passes[6].parameters.front().bytes
    );
    const auto& blocks = edited->passes.back().parameters;
    const auto bias = std::ranges::find(
        blocks, "pointShadowParameters", &ShaderParameterBlock::name
    );
    ASSERT_NE(bias, blocks.end());
    PointShadowParameters parameters;
    ASSERT_EQ(bias->bytes.size(), sizeof(parameters));
    std::memcpy(&parameters, bias->bytes.data(), sizeof(parameters));
    EXPECT_EQ(parameters.receiverBias, settings.pointReceiverBias);
    EXPECT_EQ(parameters.nearPlane, ForwardPointShadowSettings{}.nearPlane);

    settings.pointShadowsEnabled = false;
    ASSERT_TRUE(resources->apply(settings));
    const auto directional = prepare();
    ASSERT_TRUE(directional);
    EXPECT_EQ(directional->depthTextures.size(), 1u);
    EXPECT_EQ(directional->passes.size(), 2u);

    settings.shadowsEnabled = false;
    ASSERT_TRUE(resources->apply(settings));
    const auto unshadowed = prepare();
    ASSERT_TRUE(unshadowed);
    EXPECT_TRUE(unshadowed->depthTextures.empty());
    EXPECT_EQ(unshadowed->passes.size(), 1u);

    settings.shadowsEnabled = true;
    settings.pointShadowsEnabled = true;
    ASSERT_TRUE(resources->apply(settings));
    const auto restored = prepare();
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->depthTextures, edited->depthTextures);
}

TEST(RenderSettings, MissingBloomKeepsBasePathAndReleasesPartialUpload) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources(
        test::RenderSettingsFixture::BloomShaderFiles::missingBlur
    );
    ASSERT_TRUE(resources) << resources.error().message();
    EXPECT_FALSE(resources->bloomDiagnostic().empty());
    ASSERT_TRUE(fixture.assets.waitForPending());
    EXPECT_EQ(fixture.renderer.shaderCount(), 6u);
    auto settings = resources->settings();
    settings.bloomEnabled = true;
    ASSERT_TRUE(resources->apply(settings));
    EXPECT_TRUE(resources->settings().bloomEnabled);
    const auto frame = resources->path()->prepare(
        {.views = {{.target = {0}, .drawableSize = {80, 60}}}}, {}
    );
    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->passes.size(), 2u);
}

}  // namespace
}  // namespace sl::editor
