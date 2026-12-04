#include <gtest/gtest.h>

#include <array>

#include "starlight/renderer/frontend/RenderGraph.hh"
#include "starlight/renderer/rhi/GraphicsPipeline.hh"

namespace {

using namespace sl;

TEST(DepthTextureDescription, RequiresSquareCubeFacesAndKnownShapes) {
    DepthTextureDescription description{.width = 8, .height = 16};
    EXPECT_TRUE(description.validate());
    description.shape = TextureShape::cube;
    EXPECT_FALSE(description.validate());
    description.width = description.height;
    EXPECT_TRUE(description.validate());
    description.shape = static_cast<TextureShape>(-1);
    EXPECT_FALSE(description.validate());
}

TEST(DepthState, RequiresADepthFormatForTestingOrWrites) {
    constexpr auto format = DepthFormat::depth32float;
    DepthState depth;
    EXPECT_TRUE(depth.validate({}));
    EXPECT_TRUE(depth.validate(format));
    depth.compare = DepthCompare::less;
    EXPECT_TRUE(depth.validate(format));
    EXPECT_FALSE(depth.validate({}));
    depth.writeEnabled = true;
    EXPECT_TRUE(depth.validate(format));
    depth.compare = DepthCompare::always;
    EXPECT_FALSE(depth.validate({}));
}

TEST(DepthState, RejectsUnsupportedFormatsAndComparisons) {
    DepthState state;
    EXPECT_FALSE(state.validate(static_cast<DepthFormat>(-1)));
    constexpr auto format = DepthFormat::depth32float;
    state.compare = static_cast<DepthCompare>(-1);
    EXPECT_FALSE(state.validate(format));
    state.compare = static_cast<DepthCompare>(99);
    EXPECT_FALSE(state.validate(format));
    for (const auto compare :
         {DepthCompare::never, DepthCompare::less, DepthCompare::equal,
          DepthCompare::lessEqual, DepthCompare::greater,
          DepthCompare::notEqual, DepthCompare::greaterEqual,
          DepthCompare::always}) {
        state.compare = compare;
        EXPECT_TRUE(state.validate(format));
    }
}

TEST(
    GraphicsPipelineDescription, FormatsComparisonAndWritesAffectCacheIdentity
) {
    const GraphicsPipelineDescription base{
        .attachmentFormats = {.color = TextureFormat::bgra8unorm}
    };
    auto changed = base;
    changed.attachmentFormats.color.reset();
    EXPECT_NE(base, changed);
    changed.attachmentFormats.color = TextureFormat::rgba8unorm;
    EXPECT_NE(base, changed);
    changed = base;
    changed.attachmentFormats.depth = DepthFormat::depth32float;
    EXPECT_NE(base, changed);
    const auto attached = changed;
    changed.depth.compare = DepthCompare::less;
    EXPECT_NE(attached, changed);
    const auto readOnly = changed;
    changed.depth.writeEnabled = true;
    EXPECT_NE(readOnly, changed);
}

class DepthRecorder : public RenderPassRecorder {
   public:
    std::vector<Opt<DepthAttachment>> attachments;
    std::vector<Str> passes;
    Str failedPass;
    Opt<ErrorCode> failure;
    u32 depthAcquisitions{0};

    Result<Vec2u> acquireDrawableSize(SurfaceHandle) override {
        return Error::unexpected(ErrorCode::notImplemented, "No drawable");
    }

    Result<TextureHandle> acquireSampledDepthTexture(
        const DepthTextureDescription&
    ) override {
        return TextureHandle{depthAcquisitions++, 1};
    }

    Result<TextureHandle> acquireSampledColorTexture(
        const ColorTextureDescription&
    ) override {
        return Error::unexpected(
            ErrorCode::notImplemented, "No color allocator"
        );
    }

    Result<void> renderPass(
        const RenderPassDescription& pass, const RenderPassCallback&
    ) override {
        attachments.push_back(pass.depthAttachment);
        passes.push_back(pass.label);
        if (failure && pass.label == failedPass) {
            return Error::unexpected(*failure, "Pass recording failed");
        }
        return {};
    }
};

Result<void> recordEmptyPass(
    RenderPassEncoder&, std::span<const FrameTextureBinding>
) {
    return {};
}

constexpr DepthTextureDescription frameDepthTexture{.width = 8, .height = 8};
constexpr std::array frameDepthTextures{frameDepthTexture};
constexpr FrameDepthOutput frameDepthOutput{.id = {0}};
constexpr std::array cubeTextures{DepthTextureDescription{
    .width = 8, .height = 8, .shape = TextureShape::cube
}};
constexpr FrameDepthOutput firstCubeFace{
    .id = {0}, .target = CubeFace::positiveX
};

TEST(RenderGraph, RejectsMultipleWritersForTheSameFrameDepthOutput) {
    RenderGraph graph;
    graph.addRenderPass(
        {.frameDepthOutput = frameDepthOutput}, recordEmptyPass
    );
    graph.addRenderPass(
        {.frameDepthOutput = frameDepthOutput}, recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Conflicting frame depth output: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 1);
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(
    RenderGraph,
    AcquiresOnlyWrittenDepthTexturesAndKeepsIdenticalDeclarationsDistinct
) {
    constexpr std::array textures{
        frameDepthTexture, frameDepthTexture, frameDepthTexture
    };
    constexpr FrameDepthOutput lastOutput{.id = {2}};
    RenderGraph graph;
    graph.addRenderPass({.frameDepthOutput = lastOutput}, recordEmptyPass);
    graph.addRenderPass(
        {.frameDepthOutput = frameDepthOutput}, recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, textures);
    ASSERT_TRUE(r) << r.error().message();
    EXPECT_EQ(recorder.depthAcquisitions, 2);
    ASSERT_EQ(recorder.attachments.size(), 2);
    const auto first =
        recorder.attachments[0].and_then(&DepthAttachment::textureHandle);
    const auto second =
        recorder.attachments[1].and_then(&DepthAttachment::textureHandle);
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    EXPECT_NE(*first, *second);
}

TEST(RenderGraph, RejectsAFrameDepthReadBeforeItsWriter) {
    RenderGraph graph;
    graph.addRenderPass(
        {.frameDepthReads = {{frameDepthOutput.id, "depthIndex"}}},
        recordEmptyPass
    );
    graph.addRenderPass(
        {.frameDepthOutput = frameDepthOutput}, recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Missing frame depth output: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 0);
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(RenderGraph, RejectsMismatchedFrameDepthShapesAndInvalidCubeFaces) {
    RenderGraph frameDepth;
    frameDepth.addRenderPass(
        {.frameDepthOutput = frameDepthOutput}, recordEmptyPass
    );
    DepthRecorder recorder;
    EXPECT_FALSE(frameDepth.record(recorder, cubeTextures));
    EXPECT_EQ(recorder.depthAcquisitions, 0);

    RenderGraph faceWriter;
    faceWriter.addRenderPass(
        {.frameDepthOutput = firstCubeFace}, recordEmptyPass
    );
    EXPECT_FALSE(faceWriter.record(recorder, frameDepthTextures));

    FrameDepthOutput invalid = firstCubeFace;
    invalid.target = static_cast<CubeFace>(6);
    RenderGraph invalidWriter;
    invalidWriter.addRenderPass({.frameDepthOutput = invalid}, recordEmptyPass);
    EXPECT_FALSE(invalidWriter.record(recorder, cubeTextures));

    RenderGraph wrongReadShape;
    wrongReadShape.addRenderPass(
        {.frameDepthReads = {{firstCubeFace.id, "depthIndex"}}}, recordEmptyPass
    );
    const auto r = wrongReadShape.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Frame depth read shape mismatch: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 0);
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(RenderGraph, RejectsCubeReadsThroughThe2DDepthPath) {
    const TextureHandle texture{0, 1};
    RenderGraph explicitDepth;
    explicitDepth.addRenderPass(
        {.depthAttachment =
             DepthAttachment{
                 .target = DepthCubeFace{texture, CubeFace::positiveX},
                 .storeOp = StoreOp::store
             }},
        recordEmptyPass
    );
    explicitDepth.addRenderPass(
        {.sampledDepthOutputs = {texture}}, recordEmptyPass
    );
    DepthRecorder recorder;
    EXPECT_FALSE(explicitDepth.record(recorder));
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(RenderGraph, RejectsADuplicateCubeFaceEvenAfterASkippedWrite) {
    RenderGraph graph;
    graph.addRenderPass(
        {.label = "skipped face",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .unavailableSurface = UnavailableSurfacePolicy::skipPass,
         .frameDepthOutput = firstCubeFace},
        recordEmptyPass
    );
    graph.addRenderPass({.frameDepthOutput = firstCubeFace}, recordEmptyPass);

    DepthRecorder recorder;
    recorder.failedPass = "skipped face";
    recorder.failure = ErrorCode::renderSurfaceNotDrawable;
    const auto r = graph.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Conflicting frame depth output: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 1);
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(RenderGraph, RejectsReadingACubeWhileWritingAnyFace) {
    RenderGraph graph;
    const FrameDepthRead read{
        firstCubeFace.id, "cubeDepth", TextureShape::cube
    };
    graph.addRenderPass(
        {.frameDepthOutput = firstCubeFace, .frameDepthReads = {read}},
        recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Render pass samples its own depth attachment"
    );
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(RenderGraph, RejectsReadingACubeWithMissingFaceWriters) {
    RenderGraph graph;
    graph.addRenderPass({.frameDepthOutput = firstCubeFace}, recordEmptyPass);
    const FrameDepthRead read{
        firstCubeFace.id, "cubeDepth", TextureShape::cube
    };
    graph.addRenderPass({.frameDepthReads = {read}}, recordEmptyPass);

    DepthRecorder recorder;
    const auto r = graph.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Frame depth cube requires six stored faces: 0"
    );
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(RenderGraph, RejectsAnExplicitWriteToAnAcquiredFrameDepthCube) {
    RenderGraph graph;
    graph.addRenderPass({.frameDepthOutput = firstCubeFace}, recordEmptyPass);
    const DepthAttachment alias{
        .target = DepthCubeFace{TextureHandle{0, 1}, CubeFace::negativeX},
    };
    graph.addRenderPass({.depthAttachment = alias}, recordEmptyPass);

    DepthRecorder recorder;
    const auto r = graph.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(),
        "Frame depth cube attachments must use their declared ID"
    );
    EXPECT_EQ(recorder.depthAcquisitions, 1);
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(RenderGraph, Explicit2DDiscardInvalidatesAFrameDepthRead) {
    const DepthAttachment overwrite{
        .target = DepthTexture2D{TextureHandle{0, 1}}
    };
    RenderGraph graph;
    graph.addRenderPass(
        {.frameDepthOutput = frameDepthOutput}, recordEmptyPass
    );
    graph.addRenderPass({.depthAttachment = overwrite}, recordEmptyPass);
    graph.addRenderPass(
        {.frameDepthReads = {{frameDepthOutput.id, "depthIndex"}}},
        recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(),
        "Sampled depth requires an earlier pass that stored it"
    );
    EXPECT_EQ(recorder.passes.size(), 2);
}

TEST(RenderGraph, RejectsReadingFrameDepthFromASkippedProducer) {
    RenderGraph graph;
    graph.addRenderPass(
        {.label = "producer",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .unavailableSurface = UnavailableSurfacePolicy::skipPass,
         .frameDepthOutput = frameDepthOutput},
        recordEmptyPass
    );
    graph.addRenderPass(
        {.frameDepthReads = {{frameDepthOutput.id, "depthIndex"}}},
        recordEmptyPass
    );

    DepthRecorder recorder;
    recorder.failedPass = "producer";
    recorder.failure = ErrorCode::renderSurfaceNotDrawable;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(),
        "Sampled depth requires an earlier pass that stored it"
    );
    EXPECT_EQ(recorder.passes, (std::vector<Str>{"producer"}));
}

TEST(RenderGraph, OwnsDepthAttachmentSnapshotsWithoutRequiringOneForEveryPass) {
    RenderGraph graph;
    RenderGraphPassDescription pass{
        .depthAttachment = DepthAttachment{.clearDepth = 0.25f}
    };
    graph.addRenderPass(pass, recordEmptyPass);
    pass.depthAttachment.reset();
    graph.addRenderPass(pass, recordEmptyPass);
    DepthRecorder recorder;
    ASSERT_TRUE(graph.record(recorder));
    ASSERT_EQ(recorder.attachments.size(), 2);
    ASSERT_TRUE(recorder.attachments[0]);
    EXPECT_FLOAT_EQ(recorder.attachments[0]->clearDepth, 0.25f);
    EXPECT_FALSE(recorder.attachments[1]);
}

TEST(RenderGraph, PreservesStoredDepthAcrossAnUnavailableIndependentSurface) {
    const TextureHandle depth{0, 1};
    RenderGraph graph;
    graph.addRenderPass(
        {.label = "producer",
         .depthAttachment =
             DepthAttachment{
                 .target = DepthTexture2D{depth}, .storeOp = StoreOp::store
             }},
        recordEmptyPass
    );
    graph.addRenderPass(
        {.label = "unavailable",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .unavailableSurface = UnavailableSurfacePolicy::skipPass},
        recordEmptyPass
    );
    RenderGraphPassDescription consumer{
        .label = "consumer", .sampledDepthOutputs = {depth}
    };
    graph.addRenderPass(consumer, recordEmptyPass);
    consumer.sampledDepthOutputs.front() = TextureHandle{1, 1};

    DepthRecorder recorder;
    recorder.failedPass = "unavailable";
    recorder.failure = ErrorCode::renderSurfaceNotDrawable;
    ASSERT_TRUE(graph.record(recorder));
    EXPECT_EQ(
        recorder.passes,
        (std::vector<Str>{"producer", "unavailable", "consumer"})
    );
}

TEST(RenderGraph, RejectsMissingLateAndDiscardedDepthOutputs) {
    const TextureHandle depth{0, 1};
    const RenderGraphPassDescription consumer{
        .label = "consumer", .sampledDepthOutputs = {depth}
    };
    for (const auto store : {StoreOp::store, StoreOp::discard}) {
        RenderGraph graph;
        const RenderGraphPassDescription producer{
            .label = "producer",
            .depthAttachment = DepthAttachment{
                .target = DepthTexture2D{depth}, .storeOp = store
            }
        };
        if (store == StoreOp::store) {
            graph.addRenderPass(consumer, recordEmptyPass);
        }
        graph.addRenderPass(producer, recordEmptyPass);
        if (store == StoreOp::discard) {
            graph.addRenderPass(consumer, recordEmptyPass);
        }

        DepthRecorder recorder;
        const auto r = graph.record(recorder);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
        EXPECT_EQ(recorder.passes.size(), store == StoreOp::store ? 0u : 1u);
    }

    RenderGraph graph;
    graph.addRenderPass(consumer, recordEmptyPass);
    DepthRecorder recorder;
    EXPECT_FALSE(graph.record(recorder));
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(RenderGraph, RejectsSamplingAnActiveDepthAttachment) {
    const TextureHandle depth{0, 1};
    RenderGraph graph;
    const DepthAttachment attachment{
        .target = DepthTexture2D{depth}, .storeOp = StoreOp::store
    };
    graph.addRenderPass({.depthAttachment = attachment}, recordEmptyPass);
    graph.addRenderPass(
        {.depthAttachment = attachment, .sampledDepthOutputs = {depth}},
        recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Render pass samples its own depth attachment"
    );
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(RenderGraph, StopsOnFailureOfARequiredDepthProducer) {
    const TextureHandle depth{0, 1};
    RenderGraph graph;
    graph.addRenderPass(
        {.label = "producer",
         .depthAttachment =
             DepthAttachment{
                 .target = DepthTexture2D{depth}, .storeOp = StoreOp::store
             }},
        recordEmptyPass
    );
    graph.addRenderPass(
        {.label = "consumer", .sampledDepthOutputs = {depth}}, recordEmptyPass
    );
    for (auto error :
         {ErrorCode::renderEncodingFailed,
          ErrorCode::renderSurfaceNotDrawable}) {
        DepthRecorder recorder;
        recorder.failedPass = "producer";
        recorder.failure = error;
        const auto r = graph.record(recorder);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), error);
        EXPECT_EQ(recorder.passes, (std::vector<Str>{"producer"}));
    }
}

TEST(RenderGraph, SkippedReplacementCannotPublishOlderStoredDepth) {
    const TextureHandle depth{0, 1};
    RenderGraph graph;
    const DepthAttachment attachment{
        .target = DepthTexture2D{depth}, .storeOp = StoreOp::store
    };
    graph.addRenderPass(
        {.label = "first", .depthAttachment = attachment}, recordEmptyPass
    );
    graph.addRenderPass(
        {.label = "replacement",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .depthAttachment = attachment,
         .unavailableSurface = UnavailableSurfacePolicy::skipPass},
        recordEmptyPass
    );
    graph.addRenderPass({.sampledDepthOutputs = {depth}}, recordEmptyPass);

    DepthRecorder recorder;
    recorder.failedPass = "replacement";
    recorder.failure = ErrorCode::renderSurfaceNotDrawable;
    const auto r = graph.record(recorder);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code(), kc::ErrorCode::invalidArgument);
    EXPECT_EQ(recorder.passes, (std::vector<Str>{"first", "replacement"}));
}

}  // namespace
