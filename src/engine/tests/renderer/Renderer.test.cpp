#include "starlight/renderer/Renderer.hh"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <initializer_list>
#include <kcore/Functional.hh>
#include <limits>
#include <string_view>

#include "RecordingDevice.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/RenderExecutor.hh"
#include "starlight/renderer/RendererCommandDispatcher.hh"
#include "starlight/renderer/RendererProxy.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"

namespace {

using sl::test::BusyDevice;
using sl::test::RecordingDevice;

TEST(RendererValidation, RejectsInvalidParameterBlocksBeforeAcceptance) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "surface"}};
    sl::Renderer renderer{{}, device};
    const auto surface =
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{3});
    const auto rejects = [&](std::vector<sl::ShaderParameterBlock> blocks,
                             std::string_view message) {
        SCOPED_TRACE(message);
        const auto r = renderer.submit({
            .scene =
                {.drawGroups =
                     {{.shader = device.shader,
                       .parameters = std::move(blocks)}}},
            .views = {{.target = sl::SurfaceHandle{0}}},
        });
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_NE(r.error().message().find(message), std::string::npos);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.bindings.empty());
        EXPECT_TRUE(device.frame.targets.empty());
    };
    rejects({}, "Missing shader parameter block: surface");
    rejects(
        {sl::ShaderParameterBlock::fromValue("unknown", sl::u32{3})},
        "Unknown shader parameter block: unknown"
    );
    rejects(
        {sl::ShaderParameterBlock::fromValue("surface", sl::u64{3})},
        "size mismatch for surface"
    );
    rejects({surface, surface}, "Duplicate shader parameter block: surface");

    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    ASSERT_TRUE(renderer.submit({
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader,
                   .parameters = {surface}}}},
        .views = {{.target = sl::SurfaceHandle{0}}},
    }));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 1);
    EXPECT_EQ(device.frame.bindings.front().front().bytes, surface.bytes);
}

TEST(RendererValidation, RequiresCompleteParametersForEveryItemAndView) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(sl::u32), "surface"}, {1, sizeof(sl::u32), "view"}
    };
    sl::Renderer renderer{{}, device};
    const auto surface =
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{3});
    const auto view = sl::ShaderParameterBlock::fromValue("view", sl::u32{1});
    const auto unused =
        sl::ShaderParameterBlock::fromValue("unused", sl::u32{1});
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderRequest valid{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader,
                   .parameters = {surface}}}},
        .views = {
            {.target = sl::SurfaceHandle{0}, .parameters = {view}},
            {.target = sl::SurfaceHandle{1}, .parameters = {view}},
        },
    };
    const auto rejectsView = [&](std::vector<sl::ShaderParameterBlock> blocks) {
        auto request = valid;
        request.views.back().parameters = std::move(blocks);
        const auto r = renderer.submit(request);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.targets.empty());
    };
    rejectsView({});
    rejectsView({sl::ShaderParameterBlock::fromValue("view", sl::u64{1})});
    rejectsView({sl::ShaderParameterBlock::fromValue("unknown", sl::u32{1})});
    rejectsView({view, view});
    rejectsView({view, unused, unused});
    rejectsView({view, surface});

    auto request = valid;
    request.scene.drawGroups.push_back(
        {.primitives = {{.primitive = *primitive}}, .shader = device.shader}
    );
    EXPECT_FALSE(renderer.submit(request));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_TRUE(device.frame.bindings.empty());
    request.scene.drawGroups.back().parameters = {
        sl::ShaderParameterBlock::fromValue("surface", sl::u32{9})
    };
    request.views.back().parameters.push_back(unused);
    ASSERT_TRUE(renderer.submit(request));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 4);
    EXPECT_EQ(device.frame.bindings[0][0].bytes, surface.bytes);
    EXPECT_EQ(
        device.frame.bindings[1][0].bytes,
        request.scene.drawGroups.back().parameters.front().bytes
    );
}

TEST(RendererValidation, AcceptsARequestWithNoDrawsScheduled) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "surface"}};
    sl::Renderer renderer{{}, device};
    const sl::RenderRequest request{
        .scene = {.drawGroups = {{.shader = device.shader}}},
    };
    EXPECT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_TRUE(device.frame.bindings.empty());
    EXPECT_TRUE(device.frame.targets.empty());
}

TEST(RendererValidation, ChecksSamplerSlotsWithOrWithoutTextureRequirements) {
    using namespace sl;
    RecordingDevice device;
    device.shaderDescription.resourceTables = {{
        .name = "resources",
        .size = 16,
        .arrays = {
            {ShaderResourceKind::colorTexture, 1, 0, 8, 0},
            {ShaderResourceKind::sampler, 1, 8, 8, 0}
        },
    }};
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    constexpr TextureHandle texture{0, 1};
    constexpr SamplerHandle validSampler{0, 1};

    for (const bool requireTextureKind : {false, true}) {
        SCOPED_TRACE(requireTextureKind);
        RenderRequest request{
            .views = {{.target = SurfaceHandle{0}}},
            .resources = {.textures = {texture}, .samplers = {{1, 1}}},
        };
        auto& item = request.scene.drawGroups.emplace_back();
        item.primitives = {{.primitive = *primitive}};
        item.shader = device.shader;
        item.sampledResources = request.resources;
        if (requireTextureKind) {
            item.textureRequirements = {
                {texture, ShaderResourceKind::colorTexture}
            };
        }

        const auto invalid = renderer.submit(request);
        ASSERT_FALSE(invalid);
        EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            invalid.error().message(),
            "Sampled resource index exceeds shader array capacity"
        );
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );

        request.resources.samplers = {validSampler};
        item.sampledResources.samplers = {validSampler};
        const auto recordedDraws = device.frame.sampledResources.size();
        ASSERT_TRUE(renderer.submit(request));
        ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
        ASSERT_EQ(device.frame.sampledResources.size(), recordedDraws + 1);
        EXPECT_EQ(
            device.frame.sampledResources.back().samplers,
            (std::vector{validSampler})
        );
    }
}

TEST(RenderViews, RecordsIndependentViewSnapshotsForTheSameScene) {
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(sl::Mat4f), "view"}, {1, sizeof(sl::Mat4f), "transform"}
    };
    sl::Renderer renderer{{}, device};
    const auto model =
        sl::ShaderParameterBlock::fromValue("transform", sl::Mat4f{1.0f});
    const auto first =
        sl::ShaderParameterBlock::fromValue("view", sl::Mat4f{1.0f});
    const auto second = sl::ShaderParameterBlock::fromValue(
        "view", glm::translate(sl::Mat4f{1.0f}, sl::Vec3f{2, 0, 0})
    );
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    sl::RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader,
                   .parameters = {model}}}},
        .views = {
            {.target = sl::SurfaceHandle{0}, .parameters = {first}},
            {.target = sl::SurfaceHandle{1}, .parameters = {second}}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    request.views.front().parameters.front().bytes.clear();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 2);
    ASSERT_EQ(device.frame.bindings[0].size(), 2);
    ASSERT_EQ(device.frame.bindings[1].size(), 2);
    EXPECT_EQ(device.frame.bindings[0][0].bytes, model.bytes);
    EXPECT_EQ(device.frame.bindings[1][0].bytes, model.bytes);
    EXPECT_EQ(device.frame.bindings[0][1].bytes, first.bytes);
    EXPECT_EQ(device.frame.bindings[1][1].bytes, second.bytes);
    EXPECT_EQ(
        device.frame.targets, (std::vector<sl::RenderTarget>{
                                  sl::SurfaceHandle{0}, sl::SurfaceHandle{1}
                              })
    );
}

TEST(RenderViews, SkipsUnavailableTargetAndRecordsTheNextView) {
    RecordingDevice device;
    device.frame.unavailableTarget = sl::SurfaceHandle{0};
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "view"}};
    sl::Renderer renderer{{}, device};
    const auto first = sl::ShaderParameterBlock::fromValue("view", sl::u32{1});
    const auto second = sl::ShaderParameterBlock::fromValue("view", sl::u32{2});
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::RenderRequest request{
        .scene =
            {.drawGroups =
                 {{.primitives = {{.primitive = *primitive}},
                   .shader = device.shader}}},
        .views = {
            {.target = sl::SurfaceHandle{0}, .parameters = {first}},
            {.target = sl::SurfaceHandle{1}, .parameters = {second}}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_EQ(
        device.frame.targets, (std::vector<sl::RenderTarget>{
                                  sl::SurfaceHandle{0}, sl::SurfaceHandle{1}
                              })
    );
    ASSERT_EQ(device.frame.bindings.size(), 1);
    ASSERT_EQ(device.frame.bindings.front().size(), 1);
    EXPECT_EQ(device.frame.bindings.front().front().bytes, second.bytes);
}

TEST(RendererResources, BindsOnlyEachItemsSampledResources) {
    RecordingDevice device;
    sl::Renderer renderer{{}, device};
    const sl::ShaderResourceDependencies first{
        .textures = {{0}}, .samplers = {{0}}
    };
    const sl::ShaderResourceDependencies second{
        .textures = {{7}}, .samplers = {{5}}
    };
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::DrawGroup item{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    sl::RenderRequest request{
        .scene = {.drawGroups = {item, item, item}},
        .views = {{.target = sl::SurfaceHandle{0}}},
        .resources = first,
    };
    request.scene.drawGroups[0].sampledResources = first;
    request.scene.drawGroups[1].sampledResources = second;
    const auto missingResources = renderer.submit(request);
    ASSERT_FALSE(missingResources);
    EXPECT_EQ(missingResources.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    request.resources.textures.push_back(second.textures.front());
    EXPECT_FALSE(renderer.submit(request));
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    request.resources.mergeWith(second);
    ASSERT_TRUE(renderer.submit(request));
    renderer.flushPendingFrames();
    const auto& sampled = device.frame.sampledResources;
    ASSERT_EQ(sampled.size(), 3);
    EXPECT_EQ(sampled[0].textures, first.textures);
    EXPECT_EQ(sampled[0].samplers, first.samplers);
    EXPECT_EQ(sampled[1].textures, second.textures);
    EXPECT_EQ(sampled[1].samplers, second.samplers);
    EXPECT_TRUE(sampled[2].textures.empty());
    EXPECT_TRUE(sampled[2].samplers.empty());
}

TEST(RenderViews, RejectsInvalidAndUnknownSurfacesBeforeQueueing) {
    RecordingDevice device;
    sl::Renderer renderer{{}, device};
    for (const auto invalid :
         {sl::SurfaceHandle{}, sl::SurfaceHandle{9}, sl::SurfaceHandle{0, 1}}) {
        const auto r = renderer.submit(
            {.views = {{.target = sl::SurfaceHandle{0}}, {.target = invalid}}}
        );
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.targets.empty());
    }
}

TEST(RenderViews, RetriesOwnedFramesInOrderBeforeRetiringAResource) {
    class ObservedPath final : public sl::RenderPath {
       public:
        const sl::DrawGroup* submittedItems{nullptr};
        mutable size_t preparations{0};

        sl::Result<sl::FramePlan> prepare(
            sl::RenderRequest request, const PrepareContext& lookupShader
        ) const override {
            ++preparations;
            EXPECT_EQ(request.scene.drawGroups.data(), submittedItems);
            return m_forward.prepare(std::move(request), lookupShader);
        }

       private:
        sl::ForwardRenderPath m_forward;
    };

    RecordingDevice device;
    device.busyAttempts = 2;
    device.shaderDescription.uniforms = {{0, sizeof(sl::u32), "view"}};
    sl::Config config;
    config.renderer.maxFramesInFlight = 2;
    sl::Renderer renderer{config, device};
    sl::RendererCommandDispatcher dispatcher{renderer};
    const auto path = std::make_shared<ObservedPath>();
    const auto submit = [&](const sl::RenderRequest& request) {
        sl::RendererSubmit command{.request = request, .path = path};
        path->submittedItems = command.request.scene.drawGroups.data();
        auto reply = command.completion.get_future();
        dispatcher.dispatch(std::move(command));
        return reply.get();
    };
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);

    const sl::ShaderResourceDependencies resources{
        .textures = {sl::TextureHandle{0}}
    };
    const auto first = sl::ShaderParameterBlock::fromValue("view", sl::u32{1});
    const auto second = sl::ShaderParameterBlock::fromValue("view", sl::u32{2});
    sl::RenderRequest request{
        .scene =
            {.drawGroups =
                 {
                     {.primitives = {{.primitive = *primitive}},
                      .shader = device.shader,
                      .sampledResources = resources},
                 }},
        .views = {{.target = sl::SurfaceHandle{0}, .parameters = {first}}},
        .resources = resources,
    };
    ASSERT_TRUE(submit(request));
    request.views.front() = {
        .target = sl::SurfaceHandle{1}, .parameters = {second}
    };
    ASSERT_TRUE(submit(request));
    const auto full = submit(request);
    ASSERT_FALSE(full);
    EXPECT_EQ(full.error().code(), sl::ErrorCode::tooManyFrameRequests);
    request = {};
    EXPECT_EQ(path->preparations, 2);

    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.targets.empty());
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    ASSERT_EQ(device.frame.targets.size(), 1);
    EXPECT_EQ(
        device.frame.targets.front(), sl::RenderTarget{sl::SurfaceHandle{0}}
    );
    EXPECT_EQ(device.frame.indexedDraws, 1);

    renderer.destroyTexture(resources.textures.front());
    ASSERT_EQ(device.frame.targets.size(), 2);
    EXPECT_EQ(
        device.frame.targets.back(), sl::RenderTarget{sl::SurfaceHandle{1}}
    );
    ASSERT_EQ(device.frame.bindings.size(), 2);
    ASSERT_EQ(device.frame.bindings[0].size(), 1);
    ASSERT_EQ(device.frame.bindings[1].size(), 1);
    EXPECT_EQ(device.frame.bindings[0].front().bytes, first.bytes);
    EXPECT_EQ(device.frame.bindings[1].front().bytes, second.bytes);
    ASSERT_EQ(device.frame.sampledResources.size(), 2);
    EXPECT_EQ(device.frame.sampledResources[0].textures, resources.textures);
    EXPECT_EQ(device.frame.sampledResources[1].textures, resources.textures);
    EXPECT_EQ(device.frame.indexedDraws, 2);
    EXPECT_EQ(path->preparations, 2);
    EXPECT_EQ(
        device.events, (std::vector<std::string>{
                           "busy", "busy", "submit", "submit", "idle", "destroy"
                       })
    );
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

TEST(RenderViews, ReportsPreparationErrorsAndAcceptsFramesWithoutPasses) {
    class TestPath final : public sl::RenderPath {
       public:
        explicit TestPath(bool returnEmpty) : m_returnEmpty(returnEmpty) {}

        sl::Result<sl::FramePlan> prepare(
            sl::RenderRequest, const PrepareContext&
        ) const override {
            if (m_returnEmpty) {
                return sl::FramePlan{};
            }
            return sl::Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unsupported by fixture path"
            );
        }

       private:
        bool m_returnEmpty;
    };

    for (const bool returnEmpty : {false, true}) {
        RecordingDevice device;
        sl::Renderer renderer{{}, device};
        const auto r = renderer.submit(
            {.views = {{.target = sl::SurfaceHandle{0}}}}, TestPath{returnEmpty}
        );
        if (returnEmpty) {
            ASSERT_TRUE(r);
            EXPECT_EQ(
                renderer.processPendingFrame(), sl::FrameProgress::consumed
            );
            EXPECT_TRUE(device.frame.targets.empty());
        } else {
            ASSERT_FALSE(r);
            EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
            EXPECT_EQ(r.error().message(), "Unsupported by fixture path");
        }
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    }
}

TEST(RenderViews, RejectsMissingDrawListsBeforeQueueing) {
    class InvalidPath final : public sl::RenderPath {
       public:
        sl::Result<sl::FramePlan> prepare(
            sl::RenderRequest, const PrepareContext&
        ) const override {
            return sl::FramePlan{
                .passes = {{
                    .description =
                        {.colorAttachments =
                             {{.target = sl::SurfaceHandle{0}}}},
                    .drawLists = {{}},
                }},
            };
        }
    };

    RecordingDevice device;
    sl::Renderer renderer{{}, device};
    const auto r = renderer.submit({}, InvalidPath{});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Pass draw list is missing its groups");
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
}

TEST(RenderViews, RecordsOrderedDrawListsWithDifferentDepthStatesInOnePass) {
    using namespace sl;
    class DrawListPath final : public RenderPath {
       public:
        PassPlan pass;

        Result<FramePlan> prepare(
            RenderRequest, const PrepareContext&
        ) const override {
            return FramePlan{.passes = {pass}};
        }
    };
    class DrawListDevice final : public RecordingDevice {
       public:
        std::vector<DepthState> depths;

        Result<GraphicsPipelineHandle> createGraphicsPipeline(
            const GraphicsPipelineDescription& description
        ) override {
            depths.push_back(description.depth);
            return GraphicsPipelineHandle{u32(depths.size())};
        }
    };

    DrawListDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(u32), "view"}, {1, sizeof(u32), "draw"}
    };
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive) << primitive.error().message();

    const auto first = ShaderParameterBlock::fromValue("draw", u32{1});
    const auto second = ShaderParameterBlock::fromValue("draw", u32{2});
    const auto shared = ShaderParameterBlock::fromValue("view", u32{3});
    const auto makeItem = [&](const ShaderParameterBlock& block) {
        return DrawGroup{
            .primitives = {{.primitive = *primitive}},
            .shader = device.shader,
            .parameters = {block},
        };
    };
    const auto firstGroup = makeItem(first);
    const auto secondGroup = makeItem(second);
    const auto firstDraws =
        std::make_shared<const DrawGroupList>(std::vector{secondGroup});
    const auto secondDraws = std::make_shared<const DrawGroupList>(
        std::vector{firstGroup, secondGroup}
    );
    const DepthState write{.compare = DepthCompare::less, .writeEnabled = true};
    const DepthState read{.compare = DepthCompare::equal};
    DrawListPath path;
    path.pass = {
        .description =
            {
                .colorAttachments = {{.target = SurfaceHandle{0}}},
                .depthAttachment =
                    PassDepth{
                        .target = WindowDepth{}, .storeOp = StoreOp::discard
                    },
            },
        .parameters = {shared},
        .drawLists = {
            {.draws = firstDraws, .depth = write},
            {.draws = secondDraws, .depth = read},
        },
    };
    const auto rejects = [&](std::string_view message) {
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    path.pass.drawLists.front().depth = DepthState{};
    path.pass.description.depthAttachment.reset();
    rejects("Depth testing or writes require a depth attachment");
    path.pass.description.depthAttachment =
        PassDepth{.target = WindowDepth{}, .storeOp = StoreOp::discard};
    path.pass.drawLists.front().depth = write;

    auto invalidGroup = firstGroup;
    invalidGroup.parameters.clear();
    path.pass.drawLists.back().draws =
        std::make_shared<const DrawGroupList>(std::vector{invalidGroup});
    rejects("Missing shader parameter block: draw");

    invalidGroup.primitives = {{.primitive = PrimitiveHandle{91, 1}}};
    path.pass.drawLists.back().draws =
        std::make_shared<const DrawGroupList>(std::vector{invalidGroup});
    rejects("Invalid primitive dependency");

    path.pass.drawLists.back().draws = secondDraws;
    path.pass.drawLists.push_back(
        {.draws = std::make_shared<const DrawGroupList>()}
    );

    const auto accepted = renderer.submit({}, path);
    ASSERT_TRUE(accepted) << accepted.error().message();
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_FALSE(device.recordingError.valid())
        << device.recordingError.message();
    EXPECT_EQ(device.frame.targets.size(), 1);
    EXPECT_EQ(device.frame.depthAttachments.size(), 1);
    EXPECT_EQ(device.frame.indexedDraws, 3);
    EXPECT_EQ(device.depths, (std::vector{write, read}));
    const std::array expected{&second, &first, &second};
    ASSERT_EQ(device.frame.bindings.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto& blocks = device.frame.bindings[i];
        ASSERT_EQ(blocks.size(), 2);
        EXPECT_EQ(blocks.front().bytes, expected[i]->bytes);
        EXPECT_EQ(blocks.back().bytes, shared.bytes);
    }
}

TEST(RenderExecutor, HandlesCommandsWhileWaitingForAFrameSlot) {
    using namespace sl;
    class FrameRecordingDevice : public RecordingDevice {
       public:
        std::atomic_bool slotAvailable{false};
        std::promise<void> slotBusy;
        std::promise<void> frameRecorded;

        Result<void> trySubmitFrame(RecordFrame record) override {
            if (not slotAvailable.load()) {
                if (events.empty()) {
                    events.push_back("busy");
                    slotBusy.set_value();
                }
                return Error::unexpected(
                    ErrorCode::tooManyFramesInFlight, "busy"
                );
            }
            auto r = RecordingDevice::trySubmitFrame(std::move(record));
            if (r) {
                frameRecorded.set_value();
            }
            return r;
        }
    } device;
    Renderer renderer{{}, device};
    ASSERT_TRUE(renderer.submit({.views = {{.target = SurfaceHandle{0}}}}));

    auto busy = device.slotBusy.get_future();
    auto recorded = device.frameRecorded.get_future();
    RenderExecutor executor{renderer};
    KCORE_DEFER { device.slotAvailable.store(true); };
    executor.start();
    constexpr auto timeout = std::chrono::seconds{2};
    ASSERT_EQ(busy.wait_for(timeout), std::future_status::ready);

    RendererProxy proxy{executor.createSubmitter()};
    auto shader = proxy.createShaderAsync({});
    ASSERT_TRUE(shader);
    ASSERT_EQ(shader->wait_for(timeout), std::future_status::ready);
    EXPECT_TRUE(shader->get());
    EXPECT_EQ(
        recorded.wait_for(std::chrono::milliseconds{0}),
        std::future_status::timeout
    );
    device.slotAvailable.store(true);
    ASSERT_EQ(recorded.wait_for(timeout), std::future_status::ready);

    executor.stop();
    EXPECT_EQ(device.events, (std::vector<std::string>{"busy", "submit"}));
    EXPECT_FALSE(renderer.hasPendingFrames());
}

TEST(RenderViews, ProxyAcknowledgesRetirementAndOtherTargetsStillRender) {
    BusyDevice device;
    sl::Renderer renderer{{}, device};
    const auto target = renderer.attachSurface({});
    ASSERT_TRUE(target);
    const sl::RenderRequest request{.views = {{.target = *target}}};
    ASSERT_TRUE(renderer.submit(request));
    ASSERT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);

    sl::RenderExecutor executor{renderer};
    sl::RendererProxy proxy{executor.createSubmitter()};
    executor.start();
    ASSERT_TRUE(proxy.detachSurface(*target));
    EXPECT_EQ(
        device.events,
        (std::vector<std::string>{"busy", "submit", "idle", "destroy surface"})
    );
    const auto r = proxy.submit(request);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);

    const sl::RenderRequest otherRequest{.views = {{.target = {0}}}};
    ASSERT_TRUE(proxy.submit(otherRequest));
    ASSERT_TRUE(proxy.submit(otherRequest));
    ASSERT_TRUE(proxy.flushPendingFrames());
    ASSERT_EQ(device.events.size(), 6);
    EXPECT_EQ(device.events[4], "submit");
    EXPECT_EQ(device.events.back(), "submit");
}

TEST(RenderViews, RecordingErrorStopsTheFrameAndAllowsLaterRequests) {
    RecordingDevice device;
    device.frame.parameterError = sl::Error{
        kc::ErrorCode::invalidArgument, "Injected parameter binding failure"
    };
    sl::Renderer renderer{{}, device};
    const auto primitive =
        renderer.createPrimitive(sl::ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const sl::DrawGroup item{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    const sl::RenderRequest request{
        .scene = {.drawGroups = {item, item}},
        .views = {
            {.target = sl::SurfaceHandle{0}}, {.target = sl::SurfaceHandle{1}}
        },
    };
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_EQ(device.recordingError.code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        device.recordingError.message(), "Injected parameter binding failure"
    );
    EXPECT_EQ(device.frame.bindings.size(), 1);
    EXPECT_EQ(device.frame.targets.size(), 1);
    EXPECT_EQ(device.frame.indexedDraws, 0);

    device.frame.parameterError.reset();
    ASSERT_TRUE(renderer.submit(request));
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid());
    EXPECT_EQ(device.frame.bindings.size(), 5);
    EXPECT_EQ(device.frame.targets.size(), 3);
    EXPECT_EQ(device.frame.indexedDraws, 4);
}

}  // namespace
