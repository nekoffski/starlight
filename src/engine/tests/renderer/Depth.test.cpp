#include <gtest/gtest.h>

#include <array>

#include "PassSequence.hh"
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
constexpr FrameDepthId depthId{0};
constexpr PassDepth depthOutput{.target = Depth2D{depthId}};
constexpr std::array cubeTextures{DepthTextureDescription{
    .width = 8, .height = 8, .shape = TextureShape::cube
}};
constexpr PassDepth firstCubeFace{
    .target = CubeFaceDepth{depthId, CubeFace::positiveX}
};

TEST(FramePassRecorder, RejectsMultipleWritersForTheSameFrameDepthOutput) {
    for (const bool skipFirst : {false, true}) {
        SCOPED_TRACE(skipFirst);
        sl::test::PassSequence graph;
        graph.addRenderPass(
            {.label = "first",
             .colorAttachments = {{.target = SurfaceHandle{0}}},
             .depthAttachment = depthOutput,
             .unavailableSurface = UnavailableSurfacePolicy::skipPass},
            recordEmptyPass
        );
        graph.addRenderPass({.depthAttachment = depthOutput}, recordEmptyPass);

        DepthRecorder recorder;
        if (skipFirst) {
            recorder.failedPass = "first";
            recorder.failure = ErrorCode::renderSurfaceNotDrawable;
        }
        const auto r = graph.record(recorder, frameDepthTextures);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().message(), "Conflicting frame depth output: 0");
        EXPECT_EQ(recorder.depthAcquisitions, 1);
        EXPECT_EQ(recorder.passes, (std::vector<Str>{"first"}));
    }
}

TEST(
    FramePassRecorder,
    AcquiresOnlyWrittenDepthTexturesAndKeepsIdenticalDeclarationsDistinct
) {
    constexpr std::array textures{
        frameDepthTexture, frameDepthTexture, frameDepthTexture
    };
    constexpr PassDepth lastOutput{.target = Depth2D{{2}}};
    sl::test::PassSequence graph;
    graph.addRenderPass({.depthAttachment = lastOutput}, recordEmptyPass);
    graph.addRenderPass({.depthAttachment = depthOutput}, recordEmptyPass);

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

TEST(FramePassRecorder, RejectsAFrameDepthReadBeforeItsWriter) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.frameDepthReads = {{depthId, "depthIndex"}}}, recordEmptyPass
    );
    graph.addRenderPass({.depthAttachment = depthOutput}, recordEmptyPass);

    DepthRecorder recorder;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Missing frame depth output: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 0);
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(FramePassRecorder, RejectsMismatchedFrameDepthShapesAndInvalidCubeFaces) {
    sl::test::PassSequence frameDepth;
    frameDepth.addRenderPass({.depthAttachment = depthOutput}, recordEmptyPass);
    DepthRecorder recorder;
    EXPECT_FALSE(frameDepth.record(recorder, cubeTextures));
    EXPECT_EQ(recorder.depthAcquisitions, 0);

    sl::test::PassSequence faceWriter;
    faceWriter.addRenderPass(
        {.depthAttachment = firstCubeFace}, recordEmptyPass
    );
    EXPECT_FALSE(faceWriter.record(recorder, frameDepthTextures));

    const PassDepth invalid{
        .target = CubeFaceDepth{depthId, static_cast<CubeFace>(6)}
    };
    sl::test::PassSequence invalidWriter;
    invalidWriter.addRenderPass({.depthAttachment = invalid}, recordEmptyPass);
    EXPECT_FALSE(invalidWriter.record(recorder, cubeTextures));

    sl::test::PassSequence wrongReadShape;
    wrongReadShape.addRenderPass(
        {.frameDepthReads = {{depthId, "depthIndex"}}}, recordEmptyPass
    );
    const auto r = wrongReadShape.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Frame depth read shape mismatch: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 0);
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(FramePassRecorder, RejectsADuplicateCubeFaceEvenAfterASkippedWrite) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.label = "skipped face",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .depthAttachment = firstCubeFace,
         .unavailableSurface = UnavailableSurfacePolicy::skipPass},
        recordEmptyPass
    );
    graph.addRenderPass({.depthAttachment = firstCubeFace}, recordEmptyPass);

    DepthRecorder recorder;
    recorder.failedPass = "skipped face";
    recorder.failure = ErrorCode::renderSurfaceNotDrawable;
    const auto r = graph.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().message(), "Conflicting frame depth output: 0");
    EXPECT_EQ(recorder.depthAcquisitions, 1);
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(FramePassRecorder, RejectsReadingACubeWhileWritingAnyFace) {
    sl::test::PassSequence graph;
    const FrameDepthRead read{depthId, "cubeDepth", TextureShape::cube};
    graph.addRenderPass(
        {.depthAttachment = firstCubeFace, .frameDepthReads = {read}},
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

TEST(FramePassRecorder, RejectsReadingACubeWithMissingFaceWriters) {
    sl::test::PassSequence graph;
    graph.addRenderPass({.depthAttachment = firstCubeFace}, recordEmptyPass);
    const FrameDepthRead read{depthId, "cubeDepth", TextureShape::cube};
    graph.addRenderPass({.frameDepthReads = {read}}, recordEmptyPass);

    DepthRecorder recorder;
    const auto r = graph.record(recorder, cubeTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Frame depth cube requires six stored faces: 0"
    );
    EXPECT_EQ(recorder.passes.size(), 1);
}

TEST(FramePassRecorder, RejectsReadingFrameDepthFromASkippedProducer) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.label = "producer",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .depthAttachment = depthOutput,
         .unavailableSurface = UnavailableSurfacePolicy::skipPass},
        recordEmptyPass
    );
    graph.addRenderPass(
        {.frameDepthReads = {{depthId, "depthIndex"}}}, recordEmptyPass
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

TEST(FramePassRecorder, RecordsPassesWithAndWithoutDepth) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.depthAttachment =
             PassDepth{
                 .target = WindowDepth{},
                 .clearDepth = 0.25f,
                 .storeOp = StoreOp::discard,
             }},
        recordEmptyPass
    );
    graph.addRenderPass({}, recordEmptyPass);
    DepthRecorder recorder;
    ASSERT_TRUE(graph.record(recorder));
    ASSERT_EQ(recorder.attachments.size(), 2);
    ASSERT_TRUE(recorder.attachments[0]);
    EXPECT_FLOAT_EQ(recorder.attachments[0]->clearDepth, 0.25f);
    EXPECT_FALSE(recorder.attachments[1]);
}

TEST(
    FramePassRecorder, PreservesStoredDepthAcrossAnUnavailableIndependentSurface
) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.label = "producer", .depthAttachment = depthOutput}, recordEmptyPass
    );
    graph.addRenderPass(
        {.label = "unavailable",
         .colorAttachments = {{.target = SurfaceHandle{0}}},
         .unavailableSurface = UnavailableSurfacePolicy::skipPass},
        recordEmptyPass
    );
    graph.addRenderPass(
        {.label = "consumer", .frameDepthReads = {{depthId, "depthIndex"}}},
        recordEmptyPass
    );

    DepthRecorder recorder;
    recorder.failedPass = "unavailable";
    recorder.failure = ErrorCode::renderSurfaceNotDrawable;
    ASSERT_TRUE(graph.record(recorder, frameDepthTextures));
    EXPECT_EQ(
        recorder.passes,
        (std::vector<Str>{"producer", "unavailable", "consumer"})
    );
}

TEST(FramePassRecorder, RejectsReadingDiscardedFrameDepth) {
    auto depth = depthOutput;
    depth.storeOp = StoreOp::discard;
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.label = "producer", .depthAttachment = depth}, recordEmptyPass
    );
    graph.addRenderPass(
        {.frameDepthReads = {{depthId, "depthIndex"}}}, recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(),
        "Sampled depth requires an earlier pass that stored it"
    );
    EXPECT_EQ(recorder.passes, (std::vector<Str>{"producer"}));
}

TEST(FramePassRecorder, RejectsSamplingAnActiveDepthAttachment) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.depthAttachment = depthOutput,
         .frameDepthReads = {{depthId, "depthIndex"}}},
        recordEmptyPass
    );

    DepthRecorder recorder;
    const auto r = graph.record(recorder, frameDepthTextures);
    ASSERT_FALSE(r);
    EXPECT_EQ(
        r.error().message(), "Render pass samples its own depth attachment"
    );
    EXPECT_TRUE(recorder.passes.empty());
}

TEST(FramePassRecorder, StopsOnFailureOfARequiredDepthProducer) {
    sl::test::PassSequence graph;
    graph.addRenderPass(
        {.label = "producer", .depthAttachment = depthOutput}, recordEmptyPass
    );
    graph.addRenderPass(
        {.label = "consumer", .frameDepthReads = {{depthId, "depthIndex"}}},
        recordEmptyPass
    );
    for (auto error :
         {ErrorCode::renderEncodingFailed,
          ErrorCode::renderSurfaceNotDrawable}) {
        DepthRecorder recorder;
        recorder.failedPass = "producer";
        recorder.failure = error;
        const auto r = graph.record(recorder, frameDepthTextures);
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code(), error);
        EXPECT_EQ(recorder.passes, (std::vector<Str>{"producer"}));
    }
}

}  // namespace
