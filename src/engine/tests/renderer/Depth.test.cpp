#include <gtest/gtest.h>

#include "starlight/renderer/frontend/RenderGraph.hh"
#include "starlight/renderer/rhi/GraphicsPipeline.hh"

namespace {

using namespace sl;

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

class DepthRecorder : public RenderFrameRecorder {
   public:
    std::vector<Opt<DepthAttachment>> attachments;

    Result<void> renderPass(
        const RenderPassDescription& pass, const RenderPassCallback&
    ) override {
        attachments.push_back(pass.depthAttachment);
        return {};
    }
};

TEST(RenderGraph, OwnsDepthAttachmentSnapshotsWithoutRequiringOneForEveryPass) {
    RenderGraph graph;
    RenderPassDescription pass{
        .depthAttachment = DepthAttachment{.clearDepth = 0.25f}
    };
    graph.addRenderPass(pass, [](RenderPassEncoder&) -> Result<void> {
        return {};
    });
    pass.depthAttachment.reset();
    graph.addRenderPass(pass, [](RenderPassEncoder&) -> Result<void> {
        return {};
    });
    DepthRecorder recorder;
    ASSERT_TRUE(graph.record(recorder));
    ASSERT_EQ(recorder.attachments.size(), 2);
    ASSERT_TRUE(recorder.attachments[0]);
    EXPECT_FLOAT_EQ(recorder.attachments[0]->clearDepth, 0.25f);
    EXPECT_FALSE(recorder.attachments[1]);
}

}  // namespace
