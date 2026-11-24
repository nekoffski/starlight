#include <gtest/gtest.h>

#include "starlight/renderer/frontend/RenderGraph.hh"
#include "starlight/renderer/rhi/GraphicsPipeline.hh"

namespace {

using namespace sl;

TEST(DepthState, ValidatesAttachmentPresenceIndependentlyOfTestingAndWrites) {
    EXPECT_TRUE(DepthState{}.validateAttachment({}));
    DepthState depth{.format = DepthFormat::depth32float};
    EXPECT_TRUE(depth.validateAttachment(DepthFormat::depth32float));
    EXPECT_FALSE(depth.validateAttachment({}));
    EXPECT_FALSE(DepthState{}.validateAttachment(DepthFormat::depth32float));
    depth.compare = DepthCompare::less;
    EXPECT_TRUE(depth.validateAttachment(depth.format));
    depth.writeEnabled = true;
    EXPECT_TRUE(depth.validateAttachment(depth.format));
    depth.format.reset();
    EXPECT_FALSE(depth.validateAttachment({}));
    depth.compare = DepthCompare::always;
    EXPECT_FALSE(depth.validateAttachment({}));
    depth.writeEnabled = false;
    depth.compare = DepthCompare::equal;
    EXPECT_FALSE(depth.validateAttachment({}));
}

TEST(DepthState, RejectsUnsupportedFormatsAndComparisons) {
    DepthState state{.format = static_cast<DepthFormat>(-1)};
    EXPECT_FALSE(state.validateAttachment(state.format));
    state.format = DepthFormat::depth32float;
    state.compare = static_cast<DepthCompare>(-1);
    EXPECT_FALSE(state.validateAttachment(state.format));
    state.compare = static_cast<DepthCompare>(99);
    EXPECT_FALSE(state.validateAttachment(state.format));
    for (const auto compare :
         {DepthCompare::never, DepthCompare::less, DepthCompare::equal,
          DepthCompare::lessEqual, DepthCompare::greater,
          DepthCompare::notEqual, DepthCompare::greaterEqual,
          DepthCompare::always}) {
        state.compare = compare;
        EXPECT_TRUE(state.validateAttachment(state.format));
    }
}

TEST(
    GraphicsPipelineDescription,
    DepthFormatComparisonAndWritesAffectCacheIdentity
) {
    const GraphicsPipelineDescription base{
        .colorFormat = TextureFormat::bgra8unorm
    };
    auto changed = base;
    changed.colorFormat.reset();
    EXPECT_NE(base, changed);
    changed = base;
    changed.depth.format = DepthFormat::depth32float;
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
