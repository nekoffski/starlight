#include "starlight/renderer/frame/ForwardRenderPath.hh"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <glm/ext/matrix_clip_space.hpp>
#include <initializer_list>
#include <kcore/Functional.hh>
#include <limits>
#include <string_view>
#include <unordered_map>

#include "RecordingDevice.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/RenderExecutor.hh"
#include "starlight/renderer/Renderer.hh"
#include "starlight/renderer/RendererCommandDispatcher.hh"
#include "starlight/renderer/RendererProxy.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/PointShadowParameters.hh"
#include "starlight/renderer/postprocess/Bloom.hh"
#include "starlight/renderer/postprocess/ToneMapping.hh"

namespace {

using sl::test::RecordingDevice;

constexpr auto forwardLightingBlock = "forwardLighting";

TEST(ForwardRenderPath, BindsSharedLightingAndPreservesCustomLightBlocks) {
    using namespace sl;
    class MixedShadersDevice : public RecordingDevice {
       public:
        const ShaderHandle customShader{8, 2};
        const ShaderDescription customDescription{
            .vertexInputs = ShaderVertexInputs{},
            .uniforms = {
                {0, sizeof(CameraMatrices), "view"}, {1, sizeof(Vec4f), "light"}
            },
        };

        const ShaderDescription* getShaderDescription(
            ShaderHandle handle
        ) const override {
            return handle == customShader
                       ? &customDescription
                       : RecordingDevice::getShaderDescription(handle);
        }
    } device;
    device.shaderDescription.uniforms = {
        {0, sizeof(CameraMatrices), "view"},
        {1, sizeof(Vec4f), forwardLightingBlock},
        {2, 32, "forwardPointLight"},
    };
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const CameraMatrices first;
    const CameraMatrices second{
        .worldToView = glm::translate(Mat4f{1.0f}, Vec3f{2, 0, 0})
    };
    const auto customLight =
        ShaderParameterBlock::fromValue("light", Vec4f{1, 2, 3, 4});
    const auto stockLight = ShaderParameterBlock::fromValue(
        forwardLightingBlock, Vec4f{0, 1, 0, 0.75f}
    );
    const auto light = std::make_shared<const DirectionalLight>(
        DirectionalLight{.directionTo = {0, 2, 0}, .intensity = 0.75f}
    );
    const PointLight pointLight{
        .position = {1, 2, 3},
        .color = {0.25f, 0.5f, 0.75f},
        .intensity = 2.0f,
        .range = 4.0f,
    };
    const auto pointBlock = ShaderParameterBlock::fromValue(
        "forwardPointLight",
        std::array{Vec4f{1, 2, 3, 4}, Vec4f{0.25f, 0.5f, 0.75f, 2.0f}}
    );
    RenderRequest request{
        .scene =
            {.drawGroups =
                 {
                     {.primitives = {{.primitive = *primitive}},
                      .shader = device.shader},
                     {.primitives = {{.primitive = *primitive}},
                      .shader = device.customShader,
                      .parameters = {customLight}},
                 },
             .directionalLights = {light},
             .pointLights = {pointLight}},
        .views = {
            {.target = SurfaceHandle{0}, .camera = first},
            {.target = SurfaceHandle{1}, .camera = second}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    request.views.clear();
    request.scene.directionalLights.clear();
    request.scene.pointLights.clear();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);

    const auto& bindings = device.frame.bindings;
    ASSERT_EQ(bindings.size(), 4);
    EXPECT_EQ(device.frame.indexedDraws, 4);
    const auto firstView = ShaderParameterBlock::fromValue("view", first);
    const auto secondView = ShaderParameterBlock::fromValue("view", second);
    for (u64 viewIndex = 0; viewIndex < 2; ++viewIndex) {
        const auto& view = viewIndex == 0 ? firstView : secondView;
        const auto& stockBlocks = bindings[2 * viewIndex];
        const auto& customBlocks = bindings[2 * viewIndex + 1];
        ASSERT_EQ(stockBlocks.size(), 3);
        ASSERT_EQ(customBlocks.size(), 2);
        EXPECT_EQ(stockBlocks[0].bytes, view.bytes);
        EXPECT_EQ(stockBlocks[1].name, stockLight.name);
        EXPECT_EQ(stockBlocks[1].bytes, stockLight.bytes);
        EXPECT_EQ(stockBlocks[2].name, pointBlock.name);
        EXPECT_EQ(stockBlocks[2].bytes, pointBlock.bytes);
        EXPECT_EQ(customBlocks[0].name, customLight.name);
        EXPECT_EQ(customBlocks[0].bytes, customLight.bytes);
        EXPECT_EQ(customBlocks[1].bytes, view.bytes);
    }
}

TEST(ForwardRenderPath, RejectsInvalidTypedInputsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(CameraMatrices), "view"},
        {1, sizeof(Vec4f), forwardLightingBlock}
    };
    Renderer renderer{{}, device};
    RenderRequest request{
        .scene = {.drawGroups = {{.shader = device.shader}}},
        .views = {{.target = SurfaceHandle{0}, .camera = CameraMatrices{}}},
    };
    const auto expectRejected = [&](std::string_view message) {
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    request.scene.directionalLights = {nullptr};
    expectRejected("Missing directional light reference");

    const auto infinity = std::numeric_limits<f32>::infinity();
    for (const auto& light : std::array{
             DirectionalLight{.directionTo = {0, 0, 0}},
             DirectionalLight{.directionTo = {infinity, 0, 0}},
             DirectionalLight{.intensity = -1.0f},
             DirectionalLight{.intensity = infinity},
         }) {
        request.scene.directionalLights = {
            std::make_shared<const DirectionalLight>(light)
        };
        expectRejected("Invalid directional light");
    }

    const auto light = std::make_shared<const DirectionalLight>();
    request.scene.directionalLights = {light, light};
    expectRejected("The forward path supports one directional light");

    request.scene.directionalLights = {light};
    request.views.front().camera->worldToView[0][0] = infinity;
    expectRejected("Invalid camera matrices");
    request.views.front().camera = CameraMatrices{};

    auto& parameters = request.scene.drawGroups.front().parameters;
    parameters.push_back(
        ShaderParameterBlock::fromValue(forwardLightingBlock, Vec4f{1.0f})
    );
    expectRejected("Duplicate shader parameter block: forwardLighting");

    parameters.clear();
    EXPECT_TRUE(renderer.submit(request));
}

TEST(ForwardRenderPath, RejectsInvalidPointLightsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    RenderRequest request;
    request.views.push_back({.target = SurfaceHandle{0}});
    const auto infinity = std::numeric_limits<f32>::infinity();
    const auto nan = std::numeric_limits<f32>::quiet_NaN();
    for (const auto& light : std::array{
             PointLight{.position = {0, infinity, 0}},
             PointLight{.color = {-0.1f, 0, 0}},
             PointLight{.color = {0, nan, 0}},
             PointLight{.color = {0, 0, 1.1f}},
             PointLight{.intensity = -1.0f},
             PointLight{.intensity = infinity},
             PointLight{.range = 0.0f},
             PointLight{.range = -1.0f},
             PointLight{.range = infinity},
         }) {
        request.scene.pointLights = {light};
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(r.error().message(), "Invalid point light");
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    }

    request.scene.pointLights = {PointLight{}, PointLight{}};
    const auto r = renderer.submit(request);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "The forward path supports one point light");
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

constexpr sl::ShaderHandle rigidDepthShader{10, 1};
constexpr sl::ShaderHandle litShader{11, 1};
constexpr sl::ShaderHandle unlitShader{12, 1};
constexpr sl::ShaderHandle shadowedLitShader{13, 1};
constexpr sl::ForwardPointShadowSettings testPointShadows{
    .sampler = {4, 1},
    .resolution = 16,
};

const sl::ForwardShadowSettings testShadowSettings{
    .rigidDepth = rigidDepthShader,
    .shaders =
        {
            {litShader,
             {.supportsRigidDepth = true, .receiver = shadowedLitShader}},
            {unlitShader, {.supportsRigidDepth = true}},
        },
    .coverage = {.shadowDistance = 8.0f, .casterReach = 2.0f},
    .resolution = 32,
};

using ShadowPrograms =
    std::unordered_map<sl::ShaderHandle, sl::ShaderDescription>;

ShadowPrograms makeShadowPrograms() {
    using namespace sl;
    const ShaderDescription color{
        .entryPoints =
            {{ShaderStage::vertex, "vertexMain"},
             {ShaderStage::fragment, "fragmentMain"}},
        .vertexInputs = ShaderVertexInputs{},
        .uniforms = {{0, sizeof(TransformParameters), "transform"}},
    };
    auto caster = color;
    caster.entryPoints.erase(ShaderStage::fragment);
    caster.uniforms.push_back({1, sizeof(Mat4f), "shadowView"});
    auto receiver = color;
    receiver.uniforms.push_back({1, sizeof(Mat4f), "shadowView"});
    receiver.uniforms.push_back({2, sizeof(Vec4u), "shadowDepth"});
    receiver.resourceTables = {
        {.arrays = {{.kind = ShaderResourceKind::depthTexture}}}
    };

    return {
        {litShader, color},
        {unlitShader, color},
        {rigidDepthShader, std::move(caster)},
        {shadowedLitShader, std::move(receiver)}
    };
}

sl::Result<sl::FramePlan> prepareShadowFrame(
    sl::RenderRequest request, const ShadowPrograms& programs,
    const sl::ForwardShadowSettings& settings = testShadowSettings
) {
    return sl::ForwardRenderPath{settings}.prepare(
        std::move(request), [&](sl::ShaderHandle handle) {
            const auto found = programs.find(handle);
            return found == programs.end() ? nullptr : &found->second;
        }
    );
}

sl::RenderRequest shadowRequest(sl::PrimitiveHandle primitive) {
    using namespace sl;
    const auto transform =
        ShaderParameterBlock::fromValue("transform", TransformParameters{});
    const CameraMatrices camera{
        .viewToClip =
            glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 20.0f),
    };
    return {
        .scene =
            {
                .drawGroups =
                    {
                        {.primitives = {{.primitive = primitive}},
                         .shader = litShader,
                         .parameters = {transform}},
                        {.primitives =
                             {{.primitive = primitive,
                               .indexRange = IndexRange{6, 6}}},
                         .shader = unlitShader,
                         .parameters = {transform},
                         .castsShadows = true},
                    },
                .directionalLights =
                    {std::make_shared<const DirectionalLight>()},
            },
        .views = {{.target = SurfaceHandle{0}, .camera = camera}},
    };
}

TEST(ForwardShadows, SharesDrawsAndFitsIndependentMapsForTypedViews) {
    using namespace sl;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto secondCamera = *request.views.front().camera;
    secondCamera.worldToView = glm::translate(Mat4f{1.0f}, Vec3f{5, 0, 0});
    request.views.push_back(
        {.target = SurfaceHandle{1}, .camera = secondCamera}
    );
    request.views.push_back({.target = SurfaceHandle{2}});
    auto custom = request.scene.drawGroups.back();
    custom.shader = ShaderHandle{40, 1};
    request.scene.drawGroups.push_back(custom);

    const auto frame = prepareShadowFrame(request, makeShadowPrograms());
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 5);
    const auto& firstDepth = frame->passes[0];
    const auto& firstOpaque = frame->passes[1];
    const auto& secondDepth = frame->passes[2];
    const auto& secondOpaque = frame->passes[3];
    const auto& ordinary = frame->passes[4];

    EXPECT_EQ(firstDepth.drawLists.at(0).draws->groups.size(), 1);
    EXPECT_EQ(
        secondDepth.drawLists.at(0).draws, firstDepth.drawLists.at(0).draws
    );
    const auto& caster = firstDepth.drawLists.at(0).draws->groups.front();
    EXPECT_EQ(caster.shader, rigidDepthShader);
    EXPECT_EQ(caster.primitives, request.scene.drawGroups[1].primitives);
    EXPECT_EQ(
        caster.parameters.front().bytes,
        request.scene.drawGroups[1].parameters.front().bytes
    );
    EXPECT_EQ(firstOpaque.drawLists.at(0).draws->groups.size(), 3);
    EXPECT_EQ(
        secondOpaque.drawLists.at(0).draws, firstOpaque.drawLists.at(0).draws
    );
    EXPECT_EQ(
        firstOpaque.drawLists.at(0).draws->groups.front().shader,
        shadowedLitShader
    );
    EXPECT_EQ(
        firstOpaque.drawLists.at(0).draws->groups.at(1).shader, unlitShader
    );
    EXPECT_EQ(
        firstOpaque.drawLists.at(0).draws->groups.at(2).shader, custom.shader
    );

    ASSERT_TRUE(firstDepth.description.depthAttachment);
    ASSERT_TRUE(secondDepth.description.depthAttachment);
    const auto& first = *firstDepth.description.depthAttachment;
    const auto& second = *secondDepth.description.depthAttachment;
    const auto firstId = std::get<Depth2D>(first.target).id.value;
    const auto secondId = std::get<Depth2D>(second.target).id.value;
    EXPECT_EQ(firstId, 0);
    EXPECT_EQ(secondId, 1);
    ASSERT_EQ(frame->depthTextures.size(), 2);
    for (const auto& texture : frame->depthTextures) {
        EXPECT_EQ(texture.width, testShadowSettings.resolution);
        EXPECT_EQ(texture.height, testShadowSettings.resolution);
    }
    ASSERT_EQ(firstOpaque.description.frameDepthReads.size(), 1);
    ASSERT_EQ(secondOpaque.description.frameDepthReads.size(), 1);
    EXPECT_EQ(
        firstOpaque.description.frameDepthReads.front().id.value, firstId
    );
    EXPECT_EQ(
        secondOpaque.description.frameDepthReads.front().id.value, secondId
    );
    EXPECT_NE(
        firstDepth.parameters.front().bytes,
        secondDepth.parameters.front().bytes
    );
    for (const auto index : {0, 2}) {
        const auto& producer = frame->passes[index];
        const auto& receiver = frame->passes[index + 1];
        const auto projection = std::ranges::find(
            receiver.parameters, "shadowView", &ShaderParameterBlock::name
        );
        ASSERT_NE(projection, receiver.parameters.end());
        EXPECT_EQ(projection->bytes, producer.parameters.front().bytes);
    }
    EXPECT_TRUE(ordinary.description.frameDepthReads.empty());
    EXPECT_EQ(ordinary.drawLists.at(0).draws->groups.front().shader, litShader);
}

TEST(ForwardShadows, ResolvesMultipleReceiverProgramsIndependentlyOfCasting) {
    using namespace sl;
    constexpr ShaderHandle alternateColor{20, 1};
    constexpr ShaderHandle alternateReceiver{21, 1};
    auto programs = makeShadowPrograms();
    programs.emplace(alternateColor, programs.at(litShader));
    programs.emplace(alternateReceiver, programs.at(shadowedLitShader));
    auto settings = testShadowSettings;
    settings.shaders[alternateColor].receiver = alternateReceiver;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto alternate = request.scene.drawGroups.front();
    alternate.shader = alternateColor;
    alternate.castsShadows = true;
    request.scene.drawGroups.push_back(std::move(alternate));

    const auto frame =
        prepareShadowFrame(std::move(request), programs, settings);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 2);
    EXPECT_EQ(frame->passes[0].drawLists.at(0).draws->groups.size(), 1);
    const auto& opaque = frame->passes[1];
    ASSERT_EQ(opaque.drawLists.at(0).draws->groups.size(), 3);
    EXPECT_EQ(
        opaque.drawLists.at(0).draws->groups.front().shader, shadowedLitShader
    );
    EXPECT_EQ(opaque.drawLists.at(0).draws->groups.at(1).shader, unlitShader);
    EXPECT_EQ(
        opaque.drawLists.at(0).draws->groups.at(2).shader, alternateReceiver
    );
}

TEST(ForwardShadows, RejectsIncompatibleReceiverProgramsDuringPreparation) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto settings = testShadowSettings;
    settings.shaders.at(litShader).receiver = unlitShader;
    const auto request = shadowRequest(PrimitiveHandle{1, 1});
    const auto ordinary = prepareShadowFrame(request, programs, settings);
    ASSERT_FALSE(ordinary);
    EXPECT_EQ(ordinary.error().code(), kc::ErrorCode::invalidArgument);

    auto& receiver = programs.at(shadowedLitShader);
    receiver.resourceTables.clear();
    const auto missingDepthTable = prepareShadowFrame(request, programs);
    EXPECT_FALSE(missingDepthTable);
}

sl::ShaderDescription withPointShadowInputs(sl::ShaderDescription shader) {
    using namespace sl;
    const std::array uniforms{
        ShaderUniform{
            3, sizeof(ForwardPointLightParameters), "forwardPointLight"
        },
        ShaderUniform{
            4, sizeof(PointShadowParameters), "pointShadowParameters"
        },
        ShaderUniform{5, sizeof(FrameDepthTextureIndex), "pointShadowDepth"},
    };
    shader.uniforms.append_range(uniforms);
    shader.resourceTables.push_back({
        .arrays = {
            {.kind = ShaderResourceKind::depthCube},
            {.kind = ShaderResourceKind::sampler,
             .count = resourceTableCapacity}
        },
    });
    return shader;
}

TEST(ForwardShadows, SuppliesDisabledPointInputsToACombinedReceiver) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    receiver = withPointShadowInputs(receiver);
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    request.scene.pointLights.push_back(PointLight{});
    request.views.push_back({.target = SurfaceHandle{1}});

    const auto frame = prepareShadowFrame(request, programs);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 3);
    ASSERT_EQ(frame->depthTextures.size(), 1);
    const auto& shadowed = frame->passes[1];
    const auto& ordinary = frame->passes[2];
    EXPECT_EQ(
        shadowed.drawLists.at(0).draws->groups.front().shader, shadowedLitShader
    );
    EXPECT_EQ(ordinary.drawLists.at(0).draws->groups.front().shader, litShader);
    ASSERT_EQ(shadowed.description.frameDepthReads.size(), 1);
    EXPECT_EQ(
        shadowed.description.frameDepthReads.front().parameterName,
        "shadowDepth"
    );

    const std::array disabled{
        ShaderParameterBlock::fromValue(
            "pointShadowDepth", FrameDepthTextureIndex{}
        ),
        ShaderParameterBlock::fromValue(
            "pointShadowParameters", PointShadowParameters{}
        ),
    };
    for (const auto& block : disabled) {
        const auto found = std::ranges::find(
            shadowed.parameters, block.name, &ShaderParameterBlock::name
        );
        ASSERT_NE(found, shadowed.parameters.end());
        EXPECT_EQ(found->bytes, block.bytes);
        EXPECT_FALSE(
            std::ranges::contains(
                ordinary.parameters, block.name, &ShaderParameterBlock::name
            )
        );
    }
    EXPECT_TRUE(frame->resources.samplers.empty());
}

TEST(ForwardShadows, RejectsIncompletePointShadowReceiverInputs) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    const auto directional = receiver;
    receiver = withPointShadowInputs(directional);
    const auto request = shadowRequest(PrimitiveHandle{1, 1});
    receiver.uniforms.back().size = 4;
    EXPECT_FALSE(prepareShadowFrame(request, programs));

    receiver = withPointShadowInputs(directional);
    receiver.uniforms.pop_back();
    EXPECT_FALSE(prepareShadowFrame(request, programs));

    receiver = withPointShadowInputs(directional);
    receiver.resourceTables.back().arrays.pop_back();
    EXPECT_FALSE(prepareShadowFrame(request, programs));
}

TEST(ForwardShadows, APointOnlyReceiverDoesNotTriggerDirectionalPasses) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    programs.at(shadowedLitShader) =
        withPointShadowInputs(programs.at(litShader));
    programs.erase(rigidDepthShader);
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    request.scene.drawGroups.back().parameters.clear();

    const auto frame = prepareShadowFrame(request, programs);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 1);
    EXPECT_EQ(
        frame->passes.front().drawLists.front().draws->groups.front().shader,
        litShader
    );
    EXPECT_TRUE(frame->depthTextures.empty());
}

TEST(
    ForwardShadows,
    SharesOnePointCubeAcrossViewsAndKeepsDirectionalMapsPerCamera
) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    receiver = withPointShadowInputs(receiver);
    auto settings = testShadowSettings;
    settings.point = testPointShadows;

    for (const bool sun : {false, true}) {
        for (const bool point : {false, true}) {
            SCOPED_TRACE(
                ::testing::Message() << "sun=" << sun << ", point=" << point
            );
            auto request = shadowRequest(PrimitiveHandle{1, 1});
            if (not sun) {
                request.scene.directionalLights.clear();
            }
            auto& pointLight = request.scene.pointLights.emplace_back();
            if (not point) {
                pointLight.castsShadows = false;
            }
            auto secondCamera = *request.views.front().camera;
            secondCamera.worldToView =
                glm::translate(Mat4f{1.0f}, Vec3f{5, 0, 0});
            request.views.push_back(
                {.target = SurfaceHandle{1}, .camera = secondCamera}
            );
            request.views.push_back({.target = SurfaceHandle{2}});
            const auto frame = prepareShadowFrame(request, programs, settings);
            ASSERT_TRUE(frame) << frame.error().message();
            ASSERT_EQ(
                frame->depthTextures.size(),
                unsigned(point) + 2u * unsigned(sun)
            );
            ASSERT_EQ(
                frame->passes.size(),
                3u + 6u * unsigned(point) + 2u * unsigned(sun)
            );

            const auto firstCameraPass = 6u * unsigned(point) + unsigned(sun);
            const auto secondCameraPass = firstCameraPass + 1u + unsigned(sun);
            const auto& cameraView = frame->passes[firstCameraPass];
            const auto& secondCameraView = frame->passes[secondCameraPass];
            const auto& otherView = frame->passes.back();
            const std::array cameraPasses{firstCameraPass, secondCameraPass};
            for (size_t i = 0; i < cameraPasses.size(); ++i) {
                const auto passIndex = cameraPasses[i];
                const auto& pass = frame->passes[passIndex];
                const auto& reads = pass.description.frameDepthReads;
                ASSERT_EQ(reads.size(), unsigned(sun) + unsigned(point));
                EXPECT_EQ(
                    pass.drawLists.at(0).draws->groups.front().shader,
                    sun || point ? shadowedLitShader : litShader
                );
                if (sun) {
                    const auto& shadow = frame->passes[passIndex - 1];
                    ASSERT_TRUE(shadow.description.depthAttachment);
                    const FrameDepthId depth{unsigned(point) + i};
                    EXPECT_EQ(reads.front().id, depth);
                    EXPECT_EQ(
                        shadow.drawLists.at(0).draws,
                        frame->passes.front().drawLists.at(0).draws
                    );
                    EXPECT_EQ(
                        std::get<Depth2D>(
                            shadow.description.depthAttachment->target
                        )
                            .id,
                        depth
                    );
                }
            }
            const auto& cameraLessReceiver =
                otherView.drawLists.at(0).draws->groups.front();
            EXPECT_EQ(
                cameraLessReceiver.shader, point ? shadowedLitShader : litShader
            );
            EXPECT_EQ(
                otherView.description.frameDepthReads.size(), unsigned(point)
            );
            EXPECT_EQ(frame->resources.samplers.size(), unsigned(point));
            if (not point) {
                continue;
            }

            ASSERT_EQ(frame->depthTextures.front().shape, TextureShape::cube);
            EXPECT_EQ(
                frame->depthTextures.front().width, testPointShadows.resolution
            );
            for (u32 i = 0; i < 6; ++i) {
                const auto& faceWriter = frame->passes[i];
                ASSERT_TRUE(faceWriter.description.depthAttachment);
                const auto& output = *faceWriter.description.depthAttachment;
                const auto* cube = std::get_if<CubeFaceDepth>(&output.target);
                ASSERT_NE(cube, nullptr);
                EXPECT_EQ(cube->id.value, 0u);
                EXPECT_EQ(u32(cube->face), i);
                EXPECT_EQ(
                    faceWriter.drawLists.at(0).draws,
                    frame->passes.front().drawLists.at(0).draws
                );
            }
            const auto checkCubeRead = [](const PassPlan& pass) {
                ASSERT_FALSE(pass.description.frameDepthReads.empty());
                const auto& read = pass.description.frameDepthReads.back();
                EXPECT_EQ(read.id.value, 0u);
                EXPECT_EQ(read.expectedShape, TextureShape::cube);
                EXPECT_EQ(read.parameterName, "pointShadowDepth");
            };
            checkCubeRead(cameraView);
            checkCubeRead(secondCameraView);
            checkCubeRead(otherView);
            EXPECT_FALSE(
                std::ranges::contains(
                    otherView.parameters, "pointShadowDepth",
                    &ShaderParameterBlock::name
                )
            );
            EXPECT_EQ(
                cameraView.drawLists.at(0).draws,
                otherView.drawLists.at(0).draws
            );
            EXPECT_EQ(
                cameraLessReceiver.sampledResources.samplers,
                std::vector{testPointShadows.sampler}
            );
            const PointShadowParameters configuredPoint{
                .nearPlane = testPointShadows.nearPlane,
                .receiverBias = testPointShadows.receiverBias,
                .samplerIndex = testPointShadows.sampler.id,
            };
            const std::array expected{
                ShaderParameterBlock::fromValue("shadowView", Mat4f{1.0f}),
                ShaderParameterBlock::fromValue(
                    "shadowDepth", FrameDepthTextureIndex{}
                ),
                ShaderParameterBlock::fromValue(
                    "pointShadowParameters", configuredPoint
                ),
            };
            for (const auto& block : expected) {
                const auto found = std::ranges::find(
                    otherView.parameters, block.name,
                    &ShaderParameterBlock::name
                );
                ASSERT_NE(found, otherView.parameters.end());
                EXPECT_EQ(found->bytes, block.bytes);
            }
        }
    }
}

TEST(ForwardShadows, ValidatesPointSettingsOnlyWhenAReceiverCanUseTheMap) {
    using namespace sl;
    auto programs = makeShadowPrograms();
    auto& receiver = programs.at(shadowedLitShader);
    const auto directionalOnly = receiver;
    auto settings = testShadowSettings;
    settings.point = testPointShadows;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    request.scene.directionalLights.clear();
    request.scene.pointLights.push_back(PointLight{.castsShadows = true});

    const auto ordinary = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(ordinary) << ordinary.error().message();
    EXPECT_TRUE(ordinary->depthTextures.empty());
    receiver = withPointShadowInputs(directionalOnly);

    settings.point->nearPlane = request.scene.pointLights.front().range;
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));
    settings.point = testPointShadows;
    settings.point->sampler = {};
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));
    settings.point = testPointShadows;
    settings.point->receiverBias = -1.0f;
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));
    settings.point = testPointShadows;
    settings.point->resolution = 0;
    EXPECT_FALSE(prepareShadowFrame(request, programs, settings));

    request.scene.pointLights.front().intensity = 0.0f;
    const auto dark = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(dark) << dark.error().message();
    EXPECT_TRUE(dark->depthTextures.empty());
    request.scene.pointLights.front().intensity = 1.0f;
    request.scene.drawGroups.back().castsShadows = false;
    const auto withoutCasters = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(withoutCasters) << withoutCasters.error().message();
    EXPECT_TRUE(withoutCasters->depthTextures.empty());
}

TEST(ForwardShadows, AddsThePointSamplerOnlyToPointCapableReceivers) {
    using namespace sl;
    constexpr ShaderHandle pointColor{20, 1};
    constexpr ShaderHandle pointReceiver{21, 1};
    auto programs = makeShadowPrograms();
    programs.emplace(pointColor, programs.at(litShader));
    programs.emplace(
        pointReceiver, withPointShadowInputs(programs.at(litShader))
    );
    auto settings = testShadowSettings;
    settings.shaders[pointColor] = {
        .supportsRigidDepth = true, .receiver = pointReceiver
    };
    settings.point = testPointShadows;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto pointItem = request.scene.drawGroups.front();
    pointItem.shader = pointColor;
    pointItem.castsShadows = true;
    request.scene.drawGroups.push_back(std::move(pointItem));
    request.scene.pointLights.push_back(PointLight{.castsShadows = true});

    const auto frame = prepareShadowFrame(request, programs, settings);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 8);
    const auto& opaque = frame->passes.back();
    EXPECT_EQ(opaque.drawLists.at(0).draws->groups.size(), 3u);
    EXPECT_EQ(
        opaque.drawLists.at(0).draws->groups.front().shader, shadowedLitShader
    );
    EXPECT_TRUE(opaque.drawLists.at(0)
                    .draws->groups.front()
                    .sampledResources.samplers.empty());
    const auto& point = opaque.drawLists.at(0).draws->groups.at(2);
    EXPECT_EQ(point.shader, pointReceiver);
    EXPECT_EQ(
        point.sampledResources.samplers, (std::vector{testPointShadows.sampler})
    );
    EXPECT_EQ(frame->resources.samplers, point.sampledResources.samplers);

    const auto& casterList = frame->passes.front().drawLists.at(0);
    ASSERT_EQ(casterList.draws->groups.size(), 2);
    const auto& pointCaster = casterList.draws->groups.at(1);
    EXPECT_EQ(pointCaster.shader, rigidDepthShader);
    EXPECT_EQ(pointCaster.primitives, point.primitives);
    EXPECT_TRUE(pointCaster.sampledResources.samplers.empty());
}

TEST(ForwardShadows, OmitsDepthWorkWithoutAConsumerOrContributingCaster) {
    using namespace sl;
    const auto request = shadowRequest(PrimitiveHandle{1, 1});
    const ForwardRenderPath enabled{testShadowSettings};
    const auto expectOrdinary = [](const ForwardRenderPath& path,
                                   RenderRequest input) {
        const auto frame = path.prepare(std::move(input), {});
        ASSERT_TRUE(frame) << frame.error().message();
        ASSERT_EQ(frame->passes.size(), 1);
        EXPECT_EQ(
            frame->passes.front().drawLists.front().draws->groups.size(), 2
        );
        EXPECT_TRUE(frame->depthTextures.empty());
        const auto& pass = frame->passes.front().description;
        ASSERT_TRUE(pass.depthAttachment);
        const auto& depth = *pass.depthAttachment;
        EXPECT_TRUE(std::holds_alternative<WindowDepth>(depth.target));
        EXPECT_EQ(depth.storeOp, StoreOp::discard);
        EXPECT_TRUE(pass.frameDepthReads.empty());
    };
    expectOrdinary(ForwardRenderPath{}, request);
    auto without = request;
    without.scene.directionalLights.clear();
    expectOrdinary(enabled, without);
    without = request;
    without.scene.directionalLights = {std::make_shared<const DirectionalLight>(
        DirectionalLight{.intensity = 0.0f}
    )};
    expectOrdinary(enabled, without);
    without = request;
    without.scene.drawGroups.front().primitives.clear();
    expectOrdinary(enabled, without);
    without = request;
    without.scene.drawGroups.back().castsShadows = false;
    expectOrdinary(enabled, without);
    without = request;
    without.views.front().camera.reset();
    expectOrdinary(enabled, without);
}

TEST(ForwardShadows, RejectsMissingCasterTransformAndInvalidMapResolution) {
    using namespace sl;
    auto request = shadowRequest(PrimitiveHandle{1, 1});
    auto settings = testShadowSettings;
    settings.resolution = 0;
    const auto programs = makeShadowPrograms();
    const auto invalidMap = prepareShadowFrame(request, programs, settings);
    ASSERT_FALSE(invalidMap);
    EXPECT_EQ(invalidMap.error().code(), kc::ErrorCode::invalidArgument);

    request.scene.drawGroups.back().parameters.clear();
    const auto missingTransform = prepareShadowFrame(request, programs);
    ASSERT_FALSE(missingTransform);
    EXPECT_EQ(
        missingTransform.error().message(),
        "Shadow caster requires a transform block"
    );
}

class ShadowDevice final : public RecordingDevice {
   public:
    ShadowPrograms programs = makeShadowPrograms();

    const sl::ShaderDescription* getShaderDescription(
        sl::ShaderHandle handle
    ) const override {
        const auto program = programs.find(handle);
        return program == programs.end() ? nullptr : &program->second;
    }
    void destroyShader(sl::ShaderHandle handle) override {
        events.push_back("destroy shader");
        EXPECT_EQ(programs.erase(handle), 1);
    }
};

TEST(ForwardSkybox, AppendsOneSkyListPerCameraAfterOpaqueDraws) {
    using namespace sl;
    constexpr SkyboxBackground sky{
        .texture = {3, 1},
        .sampler = {4, 1},
        .shader = {5, 1},
        .fullscreenTriangle = {6, 1},
    };
    const ShaderDescription skyShader{
        .entryPoints = {
            {ShaderStage::vertex, "vertexMain"},
            {ShaderStage::fragment, "fragmentMain"}
        },
    };
    const RenderPath::ShaderLookup lookup = [&](ShaderHandle handle) {
        return handle == sky.shader ? &skyShader : nullptr;
    };
    const CameraMatrices camera{
        .viewToClip = glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 50.0f),
    };
    auto turn = camera;
    turn.worldToView = glm::rotate(Mat4f{1.0f}, 1.0f, Vec3f{0, 1, 0});
    const RenderRequest request{
        .scene = {.drawGroups = {{.shader = {1}}}, .background = sky},
        .views = {
            {.target = {0}, .camera = camera},
            {.target = {1}},
            {.target = {2}, .camera = turn},
        },
    };
    const auto frame = ForwardRenderPath{}.prepare(request, lookup);
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 3);
    EXPECT_TRUE(frame->colorTextures.empty());
    EXPECT_TRUE(frame->depthTextures.empty());
    EXPECT_EQ(frame->resources.textures, std::vector{sky.texture});
    EXPECT_EQ(frame->resources.samplers, std::vector{sky.sampler});
    ASSERT_EQ(frame->passes[1].drawLists.size(), 1);
    EXPECT_EQ(
        frame->passes[1].drawLists.front().draws,
        frame->passes[0].drawLists.front().draws
    );
    const std::array cameraPasses{0u, 2u};
    for (const auto i : cameraPasses) {
        const auto& pass = frame->passes[i];
        ASSERT_EQ(pass.drawLists.size(), 2);
        EXPECT_EQ(
            pass.drawLists.back().depth,
            (DepthState{.compare = DepthCompare::equal})
        );
        EXPECT_EQ(pass.drawLists.back().draws->groups.size(), 1);
        const auto& item = pass.drawLists.back().draws->groups.front();
        EXPECT_EQ(item.shader, sky.shader);
        EXPECT_FALSE(item.castsShadows);
        ASSERT_EQ(item.textureRequirements.size(), 1);
        EXPECT_EQ(
            item.textureRequirements.front().kind, ShaderResourceKind::colorCube
        );
    }
    EXPECT_NE(
        frame->passes[0]
            .drawLists.back()
            .draws->groups.front()
            .parameters.front()
            .bytes,
        frame->passes[2]
            .drawLists.back()
            .draws->groups.front()
            .parameters.front()
            .bytes
    );
}

TEST(ForwardSkybox, DrawsIntoHdrBeforeBloomAndPreservesShadowPasses) {
    using namespace sl;
    constexpr SkyboxBackground sky{
        .texture = {3, 1},
        .sampler = {4, 1},
        .shader = {15, 1},
        .fullscreenTriangle = {6, 1},
    };
    auto programs = makeShadowPrograms();
    programs.emplace(
        sky.shader, ShaderDescription{
                        .entryPoints = {
                            {ShaderStage::vertex, "vertexMain"},
                            {ShaderStage::fragment, "fragmentMain"}
                        },
                    }
    );
    const RenderPath::ShaderLookup lookup =
        [&](ShaderHandle handle) -> const ShaderDescription* {
        const auto entry = programs.find(handle);
        return entry == programs.end() ? nullptr : &entry->second;
    };
    auto request = shadowRequest({1, 1});
    request.scene.background = sky;
    request.views.front().drawableSize = {80, 60};
    ForwardRenderPathBuilder builder;
    builder.useToneMapping({.shader = {16}, .fullscreenTriangle = {6, 1}})
        .enableShadows(testShadowSettings);
    for (const bool bloom : {false, true}) {
        SCOPED_TRACE(bloom);
        if (bloom) {
            builder.enableBloom({.filters = {.extract = {17}, .blur = {18}}});
        }
        const auto path = builder.build();
        ASSERT_TRUE(path) << path.error().message();
        const auto frame = path->prepare(request, lookup);
        ASSERT_TRUE(frame) << frame.error().message();
        ASSERT_EQ(frame->passes.size(), bloom ? 6 : 3);
        ASSERT_EQ(frame->passes[0].drawLists.size(), 1);
        ASSERT_TRUE(frame->passes[0].description.depthAttachment);
        const auto& scene = frame->passes[1];
        ASSERT_EQ(scene.drawLists.size(), 2);
        ASSERT_EQ(scene.description.colorAttachments.size(), 1);
        ASSERT_TRUE(scene.description.depthAttachment);
        ASSERT_FALSE(frame->passes[2].description.frameColorReads.empty());
        EXPECT_EQ(
            std::get<FrameColorId>(
                scene.description.colorAttachments.front().target
            ),
            FrameColorId{0}
        );
        EXPECT_EQ(scene.description.depthAttachment->storeOp, StoreOp::discard);
        EXPECT_EQ(
            scene.drawLists.back().draws->groups.front().shader, sky.shader
        );
        EXPECT_EQ(
            frame->passes[2].description.frameColorReads.front().id,
            FrameColorId{0}
        );
        const auto& composite = frame->passes.back();
        EXPECT_EQ(composite.description.colorAttachments.size(), 1);
        const auto& compositeReads = composite.description.frameColorReads;
        ASSERT_EQ(compositeReads.size(), 2);
        EXPECT_EQ(compositeReads[0].id, FrameColorId{0});
        const FrameColorId bloomInput{bloom ? 3u : 0u};
        EXPECT_EQ(compositeReads[1].id, bloomInput);
    }
}

TEST(ForwardSkybox, RejectsInvalidCameraRaysAndShader) {
    using namespace sl;
    constexpr ShaderHandle skyShader{5, 1};
    ShaderDescription shader{
        .entryPoints = {{ShaderStage::vertex, "vertexMain"}},
    };
    const RenderPath::ShaderLookup lookup = [&](ShaderHandle) {
        return &shader;
    };
    RenderRequest request{
        .scene = {.background = SkyboxBackground{.shader = skyShader}},
        .views = {{.target = {0}, .camera = CameraMatrices{}}},
    };
    const auto rejects = [&](std::string_view message) {
        const auto frame = ForwardRenderPath{}.prepare(request, lookup);
        ASSERT_FALSE(frame);
        EXPECT_EQ(frame.error().message(), message);
    };
    rejects("Skybox requires a graphics shader");

    shader.entryPoints.emplace(ShaderStage::fragment, "fragmentMain");
    auto& camera = *request.views.front().camera;
    camera.viewToClip = Mat4f{0.0f};
    rejects("Invalid skybox camera projection");
    Mat4f clipToView{1.0f};
    clipToView[0].w = 2.0f;
    camera.viewToClip = glm::inverse(clipToView);
    rejects("Invalid skybox camera projection");

    camera.viewToClip = glm::perspectiveRH_ZO(1.0f, 1.0f, 0.1f, 50.0f);
    camera.worldToView = glm::scale(Mat4f{1.0f}, Vec3f{1e-30f, 1.0f, 1e30f});
    rejects("Skybox camera ray is out of range");
}

TEST(ForwardHdr, DrawsOpaqueIntoMatchingColorAndDepthBeforeToneMapping) {
    using namespace sl;
    const auto hdr =
        ForwardRenderPathBuilder{}
            .useToneMapping({.shader = {2}, .fullscreenTriangle = {3}})
            .build();
    ASSERT_TRUE(hdr) << hdr.error().message();
    const SurfaceHandle surface{2};
    const Vec4f clear{0.25f, 0.5f, 2.0f, 1.0f};
    const auto sceneBlock =
        ShaderParameterBlock::fromValue("scene", Vec4f{0.5f});
    const CameraMatrices camera{.worldToView = Mat4f{2.0f}};
    DiffuseIrradiance irradiance;
    irradiance.coefficients[0] = Vec3f{1, 2, 3};
    const RenderRequest request{
        .scene =
            {.drawGroups = {{.shader = ShaderHandle{1}}},
             .diffuseIrradiance = irradiance},
        .views = {{
            .target = surface,
            .parameters = {sceneBlock},
            .camera = camera,
            .drawableSize = {80, 60},
        }},
        .clearColor = clear,
    };

    const auto frame = hdr->prepare(request, {});
    ASSERT_TRUE(frame) << frame.error().message();
    ASSERT_EQ(frame->passes.size(), 2);
    EXPECT_EQ(
        frame->passes.front().drawLists.front().draws->groups.front().shader,
        ShaderHandle{1}
    );
    EXPECT_EQ(
        frame->passes.back().drawLists.front().draws->groups.front().shader,
        ShaderHandle{2}
    );
    EXPECT_EQ(
        frame->colorTextures,
        (std::vector<ColorTextureDescription>{{.width = 80, .height = 60}})
    );
    EXPECT_EQ(
        frame->depthTextures,
        (std::vector<DepthTextureDescription>{{.width = 80, .height = 60}})
    );

    const auto& opaque = frame->passes[0];
    ASSERT_EQ(opaque.description.colorAttachments.size(), 1);
    const auto& sceneColor = opaque.description.colorAttachments.front();
    EXPECT_EQ(sceneColor.clearColor, clear);
    EXPECT_EQ(sceneColor.storeOp, StoreOp::store);
    ASSERT_TRUE(opaque.description.depthAttachment);
    const auto& depth = *opaque.description.depthAttachment;
    EXPECT_EQ(std::get<Depth2D>(depth.target).id.value, 0);
    EXPECT_EQ(depth.storeOp, StoreOp::discard);
    EXPECT_EQ(opaque.drawLists.at(0).depth.compare, DepthCompare::less);
    EXPECT_TRUE(opaque.drawLists.at(0).depth.writeEnabled);
    EXPECT_EQ(opaque.drawLists.at(0).draws->groups.size(), 1);
    ASSERT_EQ(opaque.parameters.size(), 5);
    std::array<Vec4f, diffuseIrradianceCoefficientCount> packed{};
    packed[0] = Vec4f{1, 2, 3, 0};
    EXPECT_EQ(opaque.parameters.back().name, "diffuseIrradiance");
    EXPECT_EQ(
        opaque.parameters.back().bytes,
        ShaderParameterBlock::fromValue("diffuseIrradiance", packed).bytes
    );
    EXPECT_EQ(opaque.parameters[0].bytes, sceneBlock.bytes);
    EXPECT_EQ(
        opaque.parameters[1].bytes,
        ShaderParameterBlock::fromValue("view", camera).bytes
    );

    const auto& composite = frame->passes[1];
    const auto& reads = composite.description.frameColorReads;
    ASSERT_EQ(reads.size(), 2);
    EXPECT_EQ(reads.front().parameterName, "sceneColorIndex");
    EXPECT_EQ(reads.back().parameterName, "bloomColorIndex");
    for (const auto& read : reads) {
        EXPECT_EQ(read.id, std::get<FrameColorId>(sceneColor.target));
    }
    ASSERT_EQ(composite.description.colorAttachments.size(), 1);
    const auto& output = composite.description.colorAttachments.front();
    EXPECT_EQ(std::get<SurfaceHandle>(output.target), surface);
    EXPECT_EQ(output.storeOp, StoreOp::store);
    EXPECT_EQ(composite.drawLists.at(0).draws->groups.size(), 1);
}

TEST(ForwardHdr, RejectsInvalidViewsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    const auto hdr = ForwardRenderPathBuilder{}.useToneMapping({}).build();
    ASSERT_TRUE(hdr) << hdr.error().message();
    const auto rejects = [&](const RenderRequest& request,
                             std::string_view message) {
        const auto r = renderer.submit(request, *hdr);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.drawableAcquisitions.empty());
    };
    rejects({}, "HDR requires exactly one view");
    rejects(
        {.views = {{.target = {0}}, {.target = {1}}}},
        "HDR requires exactly one view"
    );
    rejects({.views = {{.target = {0}}}}, "Invalid color texture description");
}

TEST(ForwardRenderPathBuilder, ValidatesSettingsOnBuild) {
    using namespace sl;
    ForwardRenderPathBuilder builder;
    builder.enableBloom({});
    const auto missingToneMapping = builder.build();
    ASSERT_FALSE(missingToneMapping);
    EXPECT_EQ(
        missingToneMapping.error().message(), "Bloom requires tone mapping"
    );

    builder.useToneMapping({});
    for (const f32 strength :
         {-0.1f, 1.1f, std::numeric_limits<f32>::infinity(),
          std::numeric_limits<f32>::quiet_NaN()}) {
        const auto path = builder.enableBloom({.strength = strength}).build();
        ASSERT_FALSE(path);
        EXPECT_EQ(
            path.error().message(),
            "Bloom strength must be finite and in [0, 1]"
        );
    }

    const auto invalidExposure =
        builder.disableBloom().useToneMapping({.exposure = 0.0f}).build();
    ASSERT_FALSE(invalidExposure);
    EXPECT_EQ(invalidExposure.error().code(), kc::ErrorCode::invalidArgument);
}

TEST(ForwardRenderPathBuilder, BloomToggleKeepsExistingPathsAndShader) {
    using namespace sl;
    constexpr ShaderHandle composite{2};
    const ToneMappingSettings toneMapping{
        .shader = composite, .fullscreenTriangle = {3}
    };
    const BloomSettings bloom{.filters = {.extract = {4}, .blur = {5}}};
    const RenderRequest request{
        .views = {{.target = {0}, .drawableSize = {3, 5}}}
    };
    ForwardRenderPathBuilder builder;
    const auto hdr = builder.useToneMapping(toneMapping).build();
    ASSERT_TRUE(hdr) << hdr.error().message();
    const auto withBloom = builder.enableBloom(bloom).build();
    ASSERT_TRUE(withBloom) << withBloom.error().message();
    const auto withoutBloom = builder.disableBloom().build();
    ASSERT_TRUE(withoutBloom) << withoutBloom.error().message();
    const auto direct = builder.useSurfaceOutput().build();
    ASSERT_TRUE(direct) << direct.error().message();

    const auto directFrame = direct->prepare(request, {});
    ASSERT_TRUE(directFrame) << directFrame.error().message();
    EXPECT_EQ(directFrame->passes.size(), 1);
    EXPECT_TRUE(directFrame->colorTextures.empty());

    for (const ForwardRenderPath* path : {&*hdr, &*withoutBloom, &*withBloom}) {
        const bool usesBloom = path == &*withBloom;
        SCOPED_TRACE(usesBloom);
        const auto frame = path->prepare(request, {});
        ASSERT_TRUE(frame) << frame.error().message();
        EXPECT_EQ(frame->passes.size(), usesBloom ? 5 : 2);
        EXPECT_EQ(frame->colorTextures.size(), usesBloom ? 4 : 1);
        ASSERT_FALSE(frame->passes.back().drawLists.empty());
        const auto& item =
            frame->passes.back().drawLists.front().draws->groups.front();
        EXPECT_EQ(item.shader, composite);
        const auto& reads = frame->passes.back().description.frameColorReads;
        ASSERT_EQ(reads.size(), 2);
        EXPECT_EQ(reads.front().id, FrameColorId{0});
        EXPECT_EQ(reads.back().id, FrameColorId{usesBloom ? 3u : 0u});
        const auto expected = ShaderParameterBlock::fromValue(
            "toneMapping",
            Vec4f{1.0f, usesBloom ? bloom.strength : 0.0f, 0.0f, 0.0f}
        );
        ASSERT_FALSE(item.parameters.empty());
        EXPECT_EQ(item.parameters.front().bytes, expected.bytes);
    }
}

TEST(ForwardBloom, DefersAllFiltersUntilDrawablePreflightSucceeds) {
    using namespace sl;
    ShadowDevice device;
    constexpr ShaderHandle composite{14, 1};
    constexpr BloomFilterShaders filters{.extract = {15, 1}, .blur = {16, 1}};
    const ShaderResourceTable colorTable{
        "resources",
        0,
        resourceTableCapacity * 8,
        {{ShaderResourceKind::colorTexture, resourceTableCapacity, 0, 8, 0}}
    };
    const ShaderDescription extract{
        .vertexInputs = ShaderVertexInputs{},
        .uniforms = {{1, sizeof(Vec4u), "bloomSource"}},
        .resourceTables = {colorTable},
    };
    auto blur = extract;
    blur.uniforms.push_back({2, sizeof(Vec4i), "bloomAxis"});
    device.programs.emplace(filters.extract, extract);
    device.programs.emplace(filters.blur, std::move(blur));
    device.programs.emplace(
        composite, ShaderDescription{
                       .vertexInputs = ShaderVertexInputs{},
                       .uniforms =
                           {
                               {1, sizeof(Vec4u), "sceneColorIndex"},
                               {2, sizeof(Vec4u), "bloomColorIndex"},
                               {3, sizeof(Vec4f), "toneMapping"},
                           },
                       .resourceTables = {colorTable},
                   }
    );

    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive) << primitive.error().message();
    const ToneMappingSettings toneMapping{
        .shader = composite, .fullscreenTriangle = *primitive
    };
    const auto path = ForwardRenderPathBuilder{}
                          .enableBloom({.filters = filters, .strength = 0.5f})
                          .enableShadows(testShadowSettings)
                          .useToneMapping(toneMapping)
                          .build();
    ASSERT_TRUE(path) << path.error().message();
    auto request = shadowRequest(*primitive);
    request.views.front().drawableSize = {80, 60};
    auto r = renderer.submit(request, *path);
    ASSERT_TRUE(r) << r.error().message();

    device.busyAttempts = 1;
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.drawableAcquisitions.empty());
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(device.frame.drawableAcquisitions.size(), 1);
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());

    device.frame.drawableSize = Vec2u{101, 79};
    r = renderer.submit(request, *path);
    ASSERT_TRUE(r) << r.error().message();
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(device.frame.drawableAcquisitions.size(), 2);
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_TRUE(device.frame.targets.empty());

    request.views.front().drawableSize = *device.frame.drawableSize;
    r = renderer.submit(request, *path);
    ASSERT_TRUE(r) << r.error().message();
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(device.frame.drawableAcquisitions.size(), 3);
    const ColorTextureDescription half{.width = 51, .height = 40};
    EXPECT_EQ(
        device.frame.colorAcquisitions,
        (std::vector<ColorTextureDescription>{
            {.width = 101, .height = 79}, half, half, half
        })
    );
    const auto scene = device.frame.frameColorTexture;
    const TextureHandle bloom{scene.id + 3, scene.generation};
    ASSERT_FALSE(device.frame.sampledResources.empty());
    EXPECT_EQ(
        device.frame.sampledResources.back().textures,
        (std::vector{scene, bloom})
    );
    ASSERT_FALSE(device.frame.bindings.empty());
    const auto& blocks = device.frame.bindings.back();
    const std::array expected{
        ShaderParameterBlock::fromValue(
            "sceneColorIndex", Vec4u{scene.id, 0, 0, 0}
        ),
        ShaderParameterBlock::fromValue(
            "bloomColorIndex", Vec4u{bloom.id, 0, 0, 0}
        ),
    };
    for (const auto& block : expected) {
        const auto bound =
            std::ranges::find(blocks, block.name, &ShaderParameterBlock::name);
        ASSERT_NE(bound, blocks.end());
        EXPECT_EQ(bound->bytes, block.bytes);
    }
    ASSERT_FALSE(device.frame.targets.empty());
    EXPECT_EQ(device.frame.targets.back(), RenderTarget{SurfaceHandle{0}});
}

TEST(ForwardHdr, DropsUnavailableAndResizedFramesBeforeAnyAllocation) {
    using namespace sl;
    ShadowDevice device;
    const ShaderHandle compositeShader{14, 1};
    device.programs.emplace(
        compositeShader, ShaderDescription{
                             .vertexInputs = ShaderVertexInputs{},
                             .uniforms =
                                 {{1, sizeof(Vec4u), "sceneColorIndex"},
                                  {2, sizeof(Vec4f), "toneMapping"},
                                  {3, sizeof(Vec4u), "bloomColorIndex"}},
                             .resourceTables = {
                                 {.arrays = {
                                      {.kind = ShaderResourceKind::colorTexture,
                                       .count = resourceTableCapacity}
                                  }}
                             },
                         }
    );
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive) << primitive.error().message();
    const ToneMappingSettings toneMapping{
        .shader = compositeShader, .fullscreenTriangle = *primitive
    };
    const auto path = ForwardRenderPathBuilder{}
                          .useToneMapping(toneMapping)
                          .enableShadows(testShadowSettings)
                          .build();
    ASSERT_TRUE(path) << path.error().message();
    auto request = shadowRequest(*primitive);
    request.views.front().drawableSize = {80, 60};
    const auto queued = renderer.submit(request, *path);
    ASSERT_TRUE(queued) << queued.error().message();

    device.busyAttempts = 1;
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.drawableAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    ASSERT_EQ(device.frame.drawableAcquisitions.size(), 1);
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());

    const auto resized = renderer.submit(request, *path);
    ASSERT_TRUE(resized) << resized.error().message();
    device.frame.drawableSize = Vec2u{120, 90};
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    ASSERT_EQ(device.frame.drawableAcquisitions.size(), 2);
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_TRUE(device.frame.targets.empty());

    request.views.front().drawableSize = *device.frame.drawableSize;
    const auto recovered = renderer.submit(request, *path);
    ASSERT_TRUE(recovered) << recovered.error().message();
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(
        device.frame.drawableAcquisitions,
        (std::vector<SurfaceHandle>{{0}, {0}, {0}})
    );
    EXPECT_EQ(
        device.frame.colorAcquisitions,
        (std::vector<ColorTextureDescription>{{.width = 120, .height = 90}})
    );
    EXPECT_EQ(
        device.frame.depthAcquisitions,
        (std::vector<DepthTextureDescription>{
            {.width = 32, .height = 32}, {.width = 120, .height = 90}
        })
    );
    ASSERT_EQ(device.frame.depthAttachments.size(), 2);
    EXPECT_EQ(device.frame.depthAttachments.front().storeOp, StoreOp::store);
    EXPECT_EQ(device.frame.depthAttachments.back().storeOp, StoreOp::discard);
    EXPECT_EQ(
        device.frame.targets,
        (std::vector<RenderTarget>{
            device.frame.frameColorTexture, SurfaceHandle{0}
        })
    );
    ASSERT_FALSE(device.frame.sampledResources.empty());
    EXPECT_EQ(
        device.frame.sampledResources.back().textures,
        std::vector{device.frame.frameColorTexture}
    );
}

TEST(
    ForwardShadows,
    AcceptedPointFramesRetainPositionsAndDrainBeforeSamplerRelease
) {
    using namespace sl;
    ShadowDevice device;
    auto& receiver = device.programs.at(shadowedLitShader);
    receiver = withPointShadowInputs(device.programs.at(litShader));
    device.busyAttempts = 1;
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    auto request = shadowRequest(*primitive);
    request.scene.directionalLights.clear();
    request.scene.pointLights.push_back(PointLight{.castsShadows = true});
    auto settings = testShadowSettings;
    settings.point = testPointShadows;
    const ForwardRenderPath path{settings};

    std::vector<Bytes> expected;
    for (const f32 x : {-1.0f, 2.0f}) {
        request.scene.pointLights.front().position.x = x;
        const auto light =
            ForwardPointLightParameters::fromLights(request.scene.pointLights);
        ASSERT_TRUE(light);
        expected.push_back(
            ShaderParameterBlock::fromValue("forwardPointLight", *light).bytes
        );
        const auto queued = renderer.submit(request, path);
        ASSERT_TRUE(queued) << queued.error().message();
    }
    request.scene.pointLights.front().position.x = 9.0f;
    renderer.destroySampler(testPointShadows.sampler);
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(
        device.events, (std::vector<std::string>{
                           "busy", "submit", "submit", "idle", "destroy sampler"
                       })
    );
    ASSERT_EQ(device.frame.depthAcquisitions.size(), 2);

    std::vector<Bytes> observed;
    ASSERT_EQ(
        device.frame.bindings.size(), device.frame.sampledResources.size()
    );
    for (size_t i = 0; i < device.frame.bindings.size(); ++i) {
        const auto& binding = device.frame.bindings[i];
        const auto light = std::ranges::find(
            binding, "forwardPointLight", &ShaderParameterBlock::name
        );
        if (light == binding.end()) {
            continue;
        }
        const auto pointDepth = std::ranges::find(
            binding, "pointShadowDepth", &ShaderParameterBlock::name
        );
        ASSERT_NE(pointDepth, binding.end());
        auto cube = device.frame.frameDepthTexture;
        cube.id += static_cast<u32>(observed.size());
        const auto index = ShaderParameterBlock::fromValue(
            "pointShadowDepth", Vec4u{cube.id, 1, 0, 0}
        );
        EXPECT_EQ(pointDepth->bytes, index.bytes);
        EXPECT_EQ(device.frame.sampledResources[i].textures, std::vector{cube});
        EXPECT_EQ(
            std::ranges::find(
                binding, "shadowDepth", &ShaderParameterBlock::name
            ),
            binding.end()
        );
        observed.push_back(light->bytes);
    }
    EXPECT_EQ(observed, expected);
}

TEST(
    ForwardShadows, CommandsOwnPathsUntilPreparationAndAcceptRefreshedShaders
) {
    using namespace sl;
    ShadowDevice device;
    Renderer renderer{{}, device};
    RendererCommandDispatcher dispatcher{renderer};
    const auto dispatchWithReply = [&](auto command) {
        auto reply = command.completion.get_future();
        dispatcher.dispatch(std::move(command));
        return reply.get();
    };
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    auto request = shadowRequest(*primitive);

    ASSERT_TRUE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path = std::make_shared<const ForwardRenderPath>()
        }
    ));
    auto path = std::make_shared<const ForwardRenderPath>(testShadowSettings);
    const std::weak_ptr<const RenderPath> pathLifetime = path;
    RendererSubmit shadow{.request = request, .path = std::move(path)};
    EXPECT_FALSE(pathLifetime.expired());
    auto invalid = testShadowSettings;
    invalid.shaders.at(litShader).receiver = unlitShader;
    EXPECT_FALSE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path = std::make_shared<const ForwardRenderPath>(invalid)
        }
    ));
    ASSERT_TRUE(dispatchWithReply(std::move(shadow)));
    EXPECT_TRUE(pathLifetime.expired());

    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_EQ(device.frame.indexedDraws, 2);
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(device.frame.indexedDraws, 5);

    constexpr ShaderHandle refreshedLit{litShader.id, litShader.generation + 1};
    device.programs.emplace(refreshedLit, device.programs.at(litShader));
    dispatcher.dispatch(RendererDestroyShader{litShader});
    EXPECT_FALSE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path =
                std::make_shared<const ForwardRenderPath>(testShadowSettings)
        }
    ));

    auto refreshed = testShadowSettings;
    auto registration = refreshed.shaders.extract(litShader);
    registration.key() = refreshedLit;
    refreshed.shaders.insert(std::move(registration));
    request.scene.drawGroups.front().shader = refreshedLit;
    ASSERT_TRUE(dispatchWithReply(
        RendererSubmit{
            .request = request,
            .path = std::make_shared<const ForwardRenderPath>(refreshed)
        }
    ));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(device.frame.depthAcquisitions.size(), 2);
    EXPECT_EQ(device.frame.indexedDraws, 8);
}

TEST(
    ForwardShadows, RetainsSelectedShadersAcrossRetryAndStopsOnProducerFailure
) {
    using namespace sl;
    ShadowDevice device;
    const ForwardRenderPath path{testShadowSettings};
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    auto request = shadowRequest(*primitive);
    request.views.push_back({.target = SurfaceHandle{1}});
    request.views.push_back({.target = SurfaceHandle{0}});

    device.frame.parameterError =
        Error{ErrorCode::renderEncodingFailed, "Producer failed"};
    ASSERT_TRUE(renderer.submit(request, path));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_TRUE(device.frame.targets.empty());
    EXPECT_EQ(device.recordingError.code(), ErrorCode::renderEncodingFailed);
    device.frame.parameterError.reset();
    device.frame.depthAcquisitions.clear();
    device.frame.bindings.clear();
    device.frame.sampledResources.clear();

    device.frame.unavailableTarget = SurfaceHandle{1};
    device.busyAttempts = 1;
    ASSERT_TRUE(renderer.submit(request, path));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    renderer.destroyShader(rigidDepthShader);
    EXPECT_EQ(
        device.events,
        (std::vector<Str>{"busy", "submit", "idle", "destroy shader"})
    );
    EXPECT_EQ(device.frame.indexedDraws, 5);
    ASSERT_EQ(device.frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(
        device.frame.targets,
        (std::vector<RenderTarget>{
            SurfaceHandle{0}, SurfaceHandle{1}, SurfaceHandle{0}
        })
    );
    ASSERT_EQ(device.frame.sampledResources.size(), 5);
    EXPECT_EQ(
        device.frame.sampledResources[1].textures,
        (std::vector{device.frame.frameDepthTexture})
    );
    EXPECT_TRUE(device.frame.sampledResources[2].textures.empty());
    EXPECT_TRUE(device.frame.sampledResources[3].textures.empty());
    ASSERT_EQ(device.frame.bindings.size(), 5);
    const auto& receiverBlocks = device.frame.bindings[1];
    ASSERT_EQ(receiverBlocks.size(), 3);
    EXPECT_EQ(receiverBlocks[0].name, "transform");
    EXPECT_EQ(receiverBlocks[1].name, "shadowView");
    EXPECT_EQ(receiverBlocks[2].name, "shadowDepth");
    const auto shadowIndex = depthTextureParameter(
        "shadowDepth",
        {.textureIndex = device.frame.frameDepthTexture.id, .available = 1}
    );
    EXPECT_EQ(receiverBlocks[2].bytes, shadowIndex.bytes);
    const auto& unlitBlocks = device.frame.bindings[2];
    ASSERT_EQ(unlitBlocks.size(), 1);
    EXPECT_EQ(unlitBlocks.front().name, "transform");
    EXPECT_FALSE(renderer.submit(request, path));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

}  // namespace
