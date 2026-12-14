#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <limits>
#include <string_view>

#include "PassSequence.hh"
#include "RecordingDevice.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/Renderer.hh"
#include "starlight/renderer/frame/FrameTextureParameters.hh"

namespace {

using sl::test::CapturedFrame;
using sl::test::RecordingDevice;

class DepthDependencyPath final : public sl::RenderPath {
   public:
    sl::FramePlan frame;

    sl::Result<sl::FramePlan> prepare(
        sl::RenderRequest, const PrepareContext&
    ) const override {
        return frame;
    }
};

TEST(RenderViews, RejectsInvalidFrameDepthDependenciesBeforeQueueing) {
    using namespace sl;
    constexpr FrameDepthId id{0};
    constexpr DepthTextureDescription texture{.width = 8, .height = 8};
    constexpr DepthTextureDescription cube{
        .width = 8, .height = 8, .shape = TextureShape::cube
    };
    const FramePassDescription writer{
        .depthAttachment = PassDepth{.target = Depth2D{id}}
    };
    const FramePassDescription reader{
        .colorAttachments = {{.target = SurfaceHandle{0}}},
        .frameDepthReads = {{id, "depthIndex"}},
    };

    RecordingDevice device;
    Renderer renderer{{}, device};
    const auto rejects = [&](std::initializer_list<FramePassDescription> passes,
                             DepthTextureDescription description,
                             std::string_view message) {
        SCOPED_TRACE(message);
        DepthDependencyPath path;
        path.frame.depthTextures = {description};
        for (const auto& pass : passes) {
            path.frame.passes.push_back({.description = pass});
        }
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    };

    rejects(
        {reader}, texture,
        "Frame depth read requires an earlier storing pass: 0"
    );
    rejects(
        {reader, writer}, texture,
        "Frame depth read requires an earlier storing pass: 0"
    );
    auto discarded = writer;
    discarded.depthAttachment->storeOp = StoreOp::discard;
    rejects(
        {discarded, reader}, texture,
        "Frame depth read requires an earlier storing pass: 0"
    );
    rejects({discarded, writer}, texture, "Conflicting frame depth output: 0");

    auto feedback = writer;
    feedback.frameDepthReads = reader.frameDepthReads;
    rejects(
        {feedback}, texture, "Render pass samples its own depth attachment"
    );

    const FramePassDescription face{
        .depthAttachment =
            PassDepth{.target = CubeFaceDepth{id, CubeFace::positiveX}}
    };
    auto cubeReader = reader;
    cubeReader.frameDepthReads.front().expectedShape = TextureShape::cube;
    rejects(
        {face, cubeReader}, cube,
        "Frame depth cube requires six declared storing faces: 0"
    );
    rejects({face, face}, cube, "Conflicting frame depth output: 0");
}

TEST(RenderViews, ChecksActualCubeStoresAfterAcceptingAllDeclaredFaces) {
    using namespace sl;
    constexpr FrameDepthId id{0};
    DepthDependencyPath path;
    path.frame.depthTextures = {
        {.width = 8, .height = 8, .shape = TextureShape::cube},
    };
    for (u32 face = 0; face < cubeFaceCount; ++face) {
        FramePassDescription writer{
            .depthAttachment = PassDepth{
                .target = CubeFaceDepth{id, static_cast<CubeFace>(face)}
            },
        };
        if (face == 0) {
            writer.colorAttachments = {{.target = SurfaceHandle{1}}};
            writer.unavailableSurface = UnavailableSurfacePolicy::skipPass;
        }
        path.frame.passes.push_back({.description = std::move(writer)});
    }
    path.frame.passes.push_back({
        .description = {
            .colorAttachments = {{.target = SurfaceHandle{0}}},
            .frameDepthReads = {{id, "cubeDepth", TextureShape::cube}},
        },
    });

    for (const bool skipWriter : {false, true}) {
        SCOPED_TRACE(skipWriter);
        RecordingDevice device;
        if (skipWriter) {
            device.frame.unavailableTarget = SurfaceHandle{1};
        }
        Renderer renderer{{}, device};
        ASSERT_TRUE(renderer.submit({}, path));
        EXPECT_TRUE(device.frame.depthAcquisitions.empty());
        EXPECT_EQ(renderer.processPendingFrame(), FrameProgress::consumed);
        EXPECT_EQ(device.frame.depthAcquisitions.size(), 1);
        if (skipWriter) {
            EXPECT_EQ(
                device.recordingError.message(),
                "Frame depth cube requires six stored faces: 0"
            );
            EXPECT_EQ(
                device.frame.targets,
                (std::vector<RenderTarget>{SurfaceHandle{1}})
            );
        } else {
            EXPECT_FALSE(device.recordingError.valid());
            EXPECT_EQ(
                device.frame.targets,
                (std::vector<RenderTarget>{SurfaceHandle{1}, SurfaceHandle{0}})
            );
        }
    }
}

TEST(RenderViews, RejectsUndeclaredFrameDepthReadsAndWritesBeforeQueueing) {
    using namespace sl;
    class DepthPath final : public RenderPath {
       public:
        explicit DepthPath(FramePassDescription pass)
            : m_pass(std::move(pass)) {}

        Result<FramePlan> prepare(
            RenderRequest, const PrepareContext&
        ) const override {
            return FramePlan{
                .passes = {{.description = m_pass}},
                .depthTextures = {{.width = 8, .height = 8}},
            };
        }

       private:
        FramePassDescription m_pass;
    };

    constexpr FrameDepthId missing{1};
    const DepthPath writer{
        {.depthAttachment = PassDepth{.target = Depth2D{missing}}}
    };
    const DepthPath reader{{
        .colorAttachments = {{.target = SurfaceHandle{0}}},
        .frameDepthReads = {{missing, "depthIndex"}},
    }};
    RecordingDevice device;
    Renderer renderer{{}, device};
    for (const auto* path : {&writer, &reader}) {
        const auto r = renderer.submit({}, *path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), "Undeclared frame depth texture: 1");
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    }
}

class TestColorPath final : public sl::RenderPath {
   public:
    static constexpr sl::ColorTextureDescription color{
        .width = 8, .height = 16
    };
    sl::FramePassDescription writer{
        .colorAttachments = {
            {.target = sl::FrameColorId{0}, .loadOp = sl::LoadOp::clear}
        },
    };
    sl::FramePassDescription reader{
        .colorAttachments = {{.target = sl::SurfaceHandle{0}}},
        .frameColorReads = {{{0}, "colorIndex"}},
    };
    sl::Opt<sl::FramePassDescription> secondWriter;
    std::vector<sl::ShaderParameterBlock> readerParameters;
    bool readFirst{false};
    bool duplicateWriter{false};
    std::vector<sl::DepthTextureDescription> depthTextures;

    void addSecondColor() {
        secondWriter = sl::FramePassDescription{
            .colorAttachments = {
                {.target = sl::FrameColorId{1}, .loadOp = sl::LoadOp::clear}
            }
        };
        reader.frameColorReads.push_back({{1}, "secondColorIndex"});
    }

    sl::Result<sl::FramePlan> prepare(
        sl::RenderRequest request, const PrepareContext&
    ) const override {
        sl::FramePlan frame{
            .passes = {{.description = writer}},
            .depthTextures = depthTextures,
            .colorTextures = {color},
        };
        if (duplicateWriter) {
            frame.passes.push_back({.description = writer});
        }
        if (secondWriter) {
            frame.passes.push_back({.description = *secondWriter});
            frame.colorTextures.push_back(color);
        }
        frame.passes.push_back({
            .description = reader,
            .parameters = readerParameters,
            .drawLists = {
                {.draws = std::make_shared<const sl::DrawGroupList>(
                     std::move(request.scene.drawGroups)
                 )}
            },
        });
        if (readFirst) {
            std::swap(frame.passes.front(), frame.passes.back());
        }
        return frame;
    }
};

TEST(FrameColor, BindsNamedStoredTargetsAfterRetryingABusySlot) {
    using namespace sl;
    RecordingDevice device;
    device.busyAttempts = 1;
    device.shaderDescription.uniforms = {
        {0, sizeof(Vec4u), "colorIndex"},
        {2, sizeof(f32), "exposure"},
        {3, sizeof(Vec4u), "secondColorIndex"},
        {4, sizeof(Vec4u), "firstColorAlias"},
        {5, sizeof(Vec4u), "depthIndex"},
    };
    device.shaderDescription.resourceTables = {
        {"resources", 1, 256, {{ShaderResourceKind::colorTexture, 32, 0, 8, 0}}}
    };
    Config config;
    config.renderer.maxTextures = 32;
    Renderer renderer{config, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const auto exposure = ShaderParameterBlock::fromValue("exposure", 1.0f);
    const RenderRequest request{
        .scene = {
            .drawGroups = {
                {.primitives = {{.primitive = *primitive}},
                 .shader = device.shader,
                 .parameters = {exposure}}
            }
        }
    };
    TestColorPath path;
    path.addSecondColor();
    path.reader.frameColorReads.push_back({{0}, "firstColorAlias"});
    path.reader.frameDepthReads = {{{0}, "depthIndex"}};
    path.writer.depthAttachment = PassDepth{.target = Depth2D{{0}}};
    path.depthTextures = {
        {.width = TestColorPath::color.width,
         .height = TestColorPath::color.height}
    };
    ASSERT_TRUE(renderer.submit(request, path));
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    EXPECT_TRUE(device.frame.targets.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );
    EXPECT_FALSE(device.recordingError.valid());

    EXPECT_EQ(
        device.frame.colorAcquisitions,
        (std::vector{TestColorPath::color, TestColorPath::color})
    );
    EXPECT_EQ(device.frame.depthAcquisitions, path.depthTextures);
    const auto depth = device.frame.frameDepthTexture;
    const auto texture = device.frame.frameColorTexture;
    const TextureHandle secondTexture{texture.id + 1, texture.generation};
    EXPECT_EQ(
        device.frame.targets,
        (std::vector<RenderTarget>{texture, secondTexture, SurfaceHandle{0}})
    );
    ASSERT_EQ(device.frame.sampledResources.size(), 1);
    EXPECT_EQ(
        device.frame.sampledResources.front().textures,
        (std::vector{depth, texture, secondTexture})
    );
    ASSERT_EQ(device.frame.bindings.size(), 1);
    const std::array expected{
        exposure,
        ShaderParameterBlock::fromValue("depthIndex", Vec4u{depth.id, 1, 0, 0}),
        colorTextureParameter(
            path.reader.frameColorReads[0].parameterName, texture.id
        ),
        colorTextureParameter(
            path.reader.frameColorReads[1].parameterName, secondTexture.id
        ),
        colorTextureParameter(
            path.reader.frameColorReads[2].parameterName, texture.id
        ),
    };
    const auto& blocks = device.frame.bindings.front();
    ASSERT_EQ(blocks.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(blocks[i].name, expected[i].name);
        EXPECT_EQ(blocks[i].bytes, expected[i].bytes);
    }
    EXPECT_EQ(device.frame.indexedDraws, 1);
}

TEST(FrameColor, RejectsInvalidProducerAndReadDeclarationsBeforeQueueing) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    const auto rejects = [&](const TestColorPath& path,
                             std::string_view message) {
        SCOPED_TRACE(message);
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), message);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    };
    TestColorPath path;
    path.writer.colorAttachments.front().target = FrameColorId{1};
    rejects(path, "Invalid frame color output");
    path = {};
    path.addSecondColor();
    path.reader.frameColorReads.back().id = {2};
    rejects(path, "Invalid frame color read");
    path.reader.frameColorReads.back().id = {1};
    path.reader.frameColorReads.back().parameterName.clear();
    rejects(path, "Invalid frame color read");
    path = {};
    path.writer.frameColorReads = path.reader.frameColorReads;
    rejects(path, "Render pass samples its own frame color attachment");
    path = {};
    path.addSecondColor();
    path.secondWriter->frameColorReads = path.reader.frameColorReads;
    rejects(path, "Render pass samples its own frame color attachment");
    path = {};
    path.duplicateWriter = true;
    rejects(path, "Invalid frame color output");
    path = {};
    path.writer.colorAttachments.front().loadOp = LoadOp::load;
    rejects(path, "Invalid frame color output");
    path = {};
    path.writer.colorAttachments.push_back(
        path.reader.colorAttachments.front()
    );
    rejects(path, "Invalid frame color output");
    path = {};
    path.readFirst = true;
    rejects(path, "Frame color read requires an earlier storing pass");
    path = {};
    path.addSecondColor();
    path.secondWriter->colorAttachments.front().storeOp = StoreOp::discard;
    rejects(path, "Frame color read requires an earlier storing pass");
    path = {};
    path.writer.depthAttachment =
        PassDepth{.target = WindowDepth{}, .storeOp = StoreOp::discard};
    rejects(path, "Frame color output cannot use surface depth");
    path = {};
    path.writer.depthAttachment = PassDepth{.target = Depth2D{{0}}};
    path.depthTextures = {{.width = 8, .height = 8}};
    rejects(path, "Frame depth and color target sizes must match");
}

TEST(FrameColor, RejectsCollisionsWithNamedViewAndDepthBlocks) {
    using namespace sl;
    RecordingDevice device;
    Renderer renderer{{}, device};
    TestColorPath path;
    path.addSecondColor();
    const auto rejects = [&](std::string_view name) {
        const auto r = renderer.submit({}, path);
        ASSERT_FALSE(r);
        EXPECT_EQ(
            r.error().message(),
            Str{"Duplicate view parameter block: "} + Str{name}
        );
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
        EXPECT_TRUE(device.frame.colorAcquisitions.empty());
    };

    path.reader.frameColorReads.back().parameterName = "colorIndex";
    rejects("colorIndex");
    path.reader.frameColorReads.back().parameterName = "secondColorIndex";
    path.readerParameters = {
        ShaderParameterBlock::fromValue("secondColorIndex", Vec4u{})
    };
    rejects("secondColorIndex");
    path.readerParameters.clear();
    path.depthTextures = {
        {.width = path.color.width, .height = path.color.height}
    };
    path.writer.depthAttachment = PassDepth{.target = Depth2D{{0}}};
    path.reader.frameDepthReads = {{{0}, "secondColorIndex"}};
    rejects("secondColorIndex");
}

TEST(FrameColor, RejectsIncompatibleShaderBlocksAndColorArrays) {
    using namespace sl;
    RecordingDevice device;
    device.shaderDescription.uniforms = {
        {0, sizeof(Vec4u), "colorIndex"},
        {2, sizeof(Vec4u), "secondColorIndex"},
    };
    const ShaderResourceTable colorTable{
        "resources",
        1,
        512,
        {{ShaderResourceKind::colorTexture, resourceTableCapacity, 0, 8, 0}}
    };
    Renderer renderer{{}, device};
    RenderRequest request{.scene = {.drawGroups = {{.shader = device.shader}}}};
    TestColorPath path;
    path.addSecondColor();
    const auto rejects = [&](std::string_view message) {
        SCOPED_TRACE(message);
        const auto r = renderer.submit(request, path);
        ASSERT_FALSE(r);
        EXPECT_NE(r.error().message().find(message), std::string::npos);
        EXPECT_EQ(
            renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
        );
    };
    rejects("requires a color texture array");
    device.shaderDescription.resourceTables = {colorTable};
    auto& array =
        device.shaderDescription.resourceTables.front().arrays.front();
    array.kind = ShaderResourceKind::depthTexture;
    rejects("requires a color texture array");
    array.kind = ShaderResourceKind::colorTexture;
    --array.count;
    rejects("cannot cover the texture table");
    ++array.count;
    path.reader.frameColorReads.back().parameterName = "missingIndex";
    rejects("Unknown shader parameter block");
    path.reader.frameColorReads.back().parameterName = "secondColorIndex";
    device.shaderDescription.uniforms.back().size = sizeof(u32);
    rejects("size mismatch");
    device.shaderDescription.uniforms.back().size = sizeof(Vec4u);
    request.scene.drawGroups.front().parameters = {colorTextureParameter(
        path.reader.frameColorReads.back().parameterName, 0
    )};
    rejects("Duplicate shader parameter block");
}

TEST(FrameColor, RejectsAReadAfterTheProducerWasSkipped) {
    using namespace sl;
    TestColorPath path;
    path.addSecondColor();
    path.secondWriter->unavailableSurface = UnavailableSurfacePolicy::skipPass;
    const auto noDraw =
        [](RenderPassEncoder&,
           std::span<const FrameTextureBinding>) -> Result<void> { return {}; };
    sl::test::PassSequence graph;
    graph.addRenderPass(path.writer, noDraw);
    graph.addRenderPass(*path.secondWriter, noDraw);
    graph.addRenderPass(path.reader, noDraw);

    CapturedFrame frame;
    const std::array colors{TestColorPath::color, TestColorPath::color};
    ASSERT_TRUE(graph.record(frame, {}, colors));
    frame.targets.clear();
    frame.colorAcquisitions.clear();
    const auto first = frame.frameColorTexture;
    const TextureHandle second{first.id + 1, first.generation};
    frame.unavailableTarget = second;
    const auto r = graph.record(frame, {}, colors);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Frame color producer was skipped");
    EXPECT_EQ(frame.targets, (std::vector<RenderTarget>{first, second}));
}

TEST(
    FramePassRecorder, PublishesOneCubeAfterAllFacesStoreInTheCurrentRecording
) {
    using namespace sl;
    constexpr std::array faces{
        CubeFace::positiveX, CubeFace::negativeX, CubeFace::positiveY,
        CubeFace::negativeY, CubeFace::positiveZ, CubeFace::negativeZ,
    };
    constexpr std::array depthTextures{DepthTextureDescription{
        .width = 8, .height = 8, .shape = TextureShape::cube
    }};
    constexpr FrameDepthId cube{0};
    constexpr SurfaceHandle skippableSurface{3};
    const FrameDepthRead read{cube, "cubeDepth", TextureShape::cube};
    const auto recordFace =
        [](RenderPassEncoder&,
           std::span<const FrameTextureBinding>) -> Result<void> { return {}; };

    sl::test::PassSequence graph;
    for (const auto face : faces) {
        FramePassDescription pass{
            .depthAttachment = PassDepth{.target = CubeFaceDepth{cube, face}},
        };
        if (face == CubeFace::negativeZ) {
            pass.colorAttachments.push_back({.target = skippableSurface});
            pass.unavailableSurface = UnavailableSurfacePolicy::skipPass;
        }
        graph.addRenderPass(std::move(pass), recordFace);
    }
    struct Sample {
        TextureHandle texture;
        ShaderParameterBlock parameter;
    };
    std::vector<Sample> received;
    const auto recordRead =
        [&](RenderPassEncoder&,
            std::span<const FrameTextureBinding> bindings) -> Result<void> {
        for (const auto& binding : bindings) {
            received.push_back({binding.texture, textureParameter(binding)});
        }
        return {};
    };
    graph.addRenderPass({.frameDepthReads = {read}}, recordRead);

    CapturedFrame frame;
    auto r = graph.record(frame, depthTextures);
    ASSERT_TRUE(r) << r.error().message();
    ASSERT_EQ(frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(frame.depthAcquisitions.front(), depthTextures.front());
    ASSERT_EQ(frame.depthAttachments.size(), faces.size());
    for (u64 i = 0; i < faces.size(); ++i) {
        const auto& attachment = frame.depthAttachments[i];
        const auto* target = std::get_if<DepthCubeFace>(&attachment.target);
        ASSERT_NE(target, nullptr);
        EXPECT_EQ(target->texture, frame.frameDepthTexture);
        EXPECT_EQ(target->face, faces[i]);
        EXPECT_EQ(attachment.storeOp, StoreOp::store);
    }
    ASSERT_EQ(received.size(), 1);
    EXPECT_EQ(received.front().texture, frame.frameDepthTexture);
    const auto parameter = ShaderParameterBlock::fromValue(
        read.parameterName, Vec4u{frame.frameDepthTexture.id, 1, 0, 0}
    );
    EXPECT_EQ(received.front().parameter.name, parameter.name);
    EXPECT_EQ(received.front().parameter.bytes, parameter.bytes);

    received.clear();
    frame.unavailableTarget = skippableSurface;
    r = graph.record(frame, depthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Frame depth cube requires six stored faces: 0"
    );
    EXPECT_EQ(frame.depthAcquisitions.size(), 2);
    EXPECT_TRUE(received.empty());

    sl::test::PassSequence discardedCube;
    for (const auto face : faces) {
        discardedCube.addRenderPass(
            {.depthAttachment =
                 PassDepth{
                     .target = CubeFaceDepth{cube, face},
                     .storeOp = face == CubeFace::negativeZ ? StoreOp::discard
                                                            : StoreOp::store
                 }},
            recordFace
        );
    }
    discardedCube.addRenderPass({.frameDepthReads = {read}}, recordRead);
    const auto discarded = discardedCube.record(frame, depthTextures);
    ASSERT_FALSE(discarded);
    EXPECT_EQ(
        discarded.error().message(), "Invalid frame depth store operation"
    );
    EXPECT_TRUE(received.empty());
}

TEST(RenderViews, RejectsFramesThatCannotFitTheTextureTable) {
    using namespace sl;
    Config config;
    config.renderer.maxTextures = 1;
    RecordingDevice device;
    Renderer renderer{config, device};
    DepthDependencyPath path;
    path.frame.depthTextures.resize(2, {.width = 8, .height = 8});
    for (u32 i = 0; i < 2; ++i) {
        path.frame.passes.push_back(
            {.description = {
                 .depthAttachment =
                     PassDepth{.target = Depth2D{FrameDepthId{i}}}
             }}
        );
    }
    const auto rejected = renderer.submit({}, path);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_FALSE(renderer.hasPendingFrames());
    path.frame.passes.pop_back();
    EXPECT_TRUE(renderer.submit({}, path));
}

TEST(RenderViews, GroupsSparseDepthReadsAndRejectsConflictingSlots) {
    using namespace sl;
    RecordingDevice device;
    device.frame.frameDepthTexture = TextureHandle{0, 3};
    device.busyAttempts = 1;
    device.shaderDescription.uniforms = {
        {0, 4 * sizeof(FrameDepthTextureIndex), "maps"}
    };
    device.shaderDescription.resourceTables = {
        {.arrays = {
             {.kind = ShaderResourceKind::depthTexture,
              .count = resourceTableCapacity}
         }}
    };
    Renderer renderer{{}, device};
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    DepthDependencyPath path;
    for (u32 i = 0; i < 2; ++i) {
        path.frame.depthTextures.push_back({.width = 8, .height = 8});
        path.frame.passes.push_back(
            {.description = {
                 .depthAttachment =
                     PassDepth{.target = Depth2D{FrameDepthId{i}}}
             }}
        );
    }
    const DrawGroup group{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    path.frame.passes.push_back(
        {.description = {.colorAttachments = {{.target = SurfaceHandle{0}}}},
         .drawLists = {
             {.draws =
                  std::make_shared<const DrawGroupList>(std::vector{group})}
         }}
    );
    auto& reads = path.frame.passes.back().description.frameDepthReads;
    reads = {
        {{0}, "maps", TextureShape::texture2D, DepthArrayElement{3, 4}},
        {{1}, "maps", TextureShape::texture2D, DepthArrayElement{1, 4}}
    };
    for (auto bad :
         {DepthArrayElement{3, 4}, DepthArrayElement{4, 4},
          DepthArrayElement{1, 3}, DepthArrayElement{0, 0}}) {
        reads.back().destination = bad;
        const auto result = renderer.submit({}, path);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_FALSE(renderer.hasPendingFrames());
    }
    reads.back().destination = ScalarDepth{};
    EXPECT_FALSE(renderer.submit({}, path));
    reads.back().destination = DepthArrayElement{1, 4};
    auto& table =
        device.shaderDescription.resourceTables.front().arrays.front();
    table.count = 1;
    EXPECT_FALSE(renderer.submit({}, path));
    table.count = resourceTableCapacity;
    table.kind = ShaderResourceKind::depthCube;
    EXPECT_FALSE(renderer.submit({}, path));
    table.kind = ShaderResourceKind::depthTexture;
    ASSERT_TRUE(renderer.submit({}, path));
    EXPECT_EQ(renderer.processPendingFrame(), FrameProgress::slotBusy);
    EXPECT_EQ(renderer.processPendingFrame(), FrameProgress::consumed);
    ASSERT_EQ(device.frame.bindings.size(), 1);
    ASSERT_EQ(device.frame.bindings.front().size(), 1);
    std::array<FrameDepthTextureIndex, 4> expected{};
    expected[3] = {0, 1};
    expected[1] = {1, 1};
    EXPECT_EQ(
        device.frame.bindings.front().front().bytes,
        ShaderParameterBlock::fromValue("maps", expected).bytes
    );
    EXPECT_EQ(device.frame.sampledResources.front().textures.size(), 2);
}

TEST(RenderViews, ResolvesFrameDepthAfterABusySlotAndBindsItToTheConsumer) {
    using namespace sl;
    class DepthPath final : public RenderPath {
       public:
        Result<FramePlan> prepare(
            RenderRequest request, const PrepareContext&
        ) const override {
            constexpr FrameDepthId id{0};
            const PassDepth output{.target = Depth2D{id}, .clearDepth = 0.5f};
            const FramePassDescription reader{
                .colorAttachments = {{.target = SurfaceHandle{0}}},
                .frameDepthReads = {{id, "depthIndex"}},
            };
            return FramePlan{
                .passes =
                    {
                        {.description = {.depthAttachment = output}},
                        {.description = reader,
                         .drawLists =
                             {{.draws = std::make_shared<const DrawGroupList>(
                                   std::move(request.scene.drawGroups)
                               )}}},
                    },
                .depthTextures = {{.width = 8, .height = 16}},
            };
        }
    };

    RecordingDevice device;
    device.busyAttempts = 1;
    device.shaderDescription.uniforms = {{0, sizeof(u32), "depthIndex"}};
    Renderer renderer{{}, device};
    const DepthPath path;
    const auto primitive = renderer.createPrimitive(ProceduralGeometry::cube());
    ASSERT_TRUE(primitive);
    const DrawGroup item{
        .primitives = {{.primitive = *primitive}}, .shader = device.shader
    };
    const RenderRequest request{.scene = {.drawGroups = {item}}};

    const auto invalid = renderer.submit(request, path);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    device.shaderDescription.uniforms.front().size = sizeof(Vec4u);
    ASSERT_TRUE(renderer.submit(request, path));
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::slotBusy);
    EXPECT_TRUE(device.frame.depthAcquisitions.empty());
    EXPECT_TRUE(device.frame.depthAttachments.empty());
    EXPECT_EQ(renderer.processPendingFrame(), sl::FrameProgress::consumed);
    EXPECT_EQ(
        renderer.processPendingFrame(), sl::FrameProgress::noPendingFrame
    );

    ASSERT_EQ(device.frame.depthAcquisitions.size(), 1);
    EXPECT_EQ(
        device.frame.depthAcquisitions.front(),
        (DepthTextureDescription{.width = 8, .height = 16})
    );
    ASSERT_EQ(device.frame.depthAttachments.size(), 1);
    const auto& attachment = device.frame.depthAttachments.front();
    const auto* target = std::get_if<DepthTexture2D>(&attachment.target);
    ASSERT_NE(target, nullptr);
    EXPECT_EQ(target->texture, device.frame.frameDepthTexture);
    EXPECT_EQ(attachment.storeOp, StoreOp::store);
    EXPECT_FLOAT_EQ(attachment.clearDepth, 0.5f);
    ASSERT_EQ(device.frame.sampledResources.size(), 1);
    EXPECT_EQ(
        device.frame.sampledResources.front().textures,
        (std::vector{device.frame.frameDepthTexture})
    );
    ASSERT_EQ(device.frame.bindings.size(), 1);
    ASSERT_EQ(device.frame.bindings.front().size(), 1);
    const auto expected =
        ShaderParameterBlock::fromValue("depthIndex", Vec4u{19, 1, 0, 0});
    EXPECT_EQ(device.frame.bindings.front().front().bytes, expected.bytes);
}

}  // namespace
