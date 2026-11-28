#include <gtest/gtest.h>

#include <array>

#include "starlight/platform/metal/MetalDevice.hh"

namespace {
using namespace sl;

class MetalFrameDepth : public ::testing::Test {
    void SetUp() override {
        auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        if (not available ||
            not available->supportsFamily(MTL::GPUFamilyMetal3)) {
            GTEST_SKIP() << "A Metal 3 device is required";
        }
    }

    NS::SharedPtr<NS::AutoreleasePool> m_pool{
        NS::TransferPtr(NS::AutoreleasePool::alloc()->init())
    };
};

constexpr DepthTextureDescription smallDepth{.width = 8, .height = 8};
constexpr DepthTextureDescription wideDepth{.width = 16, .height = 8};

Result<TextureHandle> recordDepthFrame(
    RenderDevice& device, const DepthTextureDescription& description
) {
    TextureHandle depth;
    const auto r = device.trySubmitFrame([&](auto& recorder) -> Result<void> {
        const auto texture = recorder.acquireSampledDepthTexture(description);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        depth = *texture;
        return recorder.renderPass(
            {.depthAttachment =
                 DepthAttachment{.texture = depth, .storeOp = StoreOp::store}},
            [](RenderPassEncoder&) -> Result<void> { return {}; }
        );
    });
    if (not r) {
        return Error::unexpected(r.error());
    }
    return depth;
}

TEST_F(MetalFrameDepth, IsolatesFrameSlotsAndReusesDepthAfterCompletion) {
    Config config;
    config.renderer.maxFramesInFlight = 2;
    config.renderer.maxTextures = 2;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);

    const auto first = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(first) << first.error().message();
    const auto second = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(second) << second.error().message();
    EXPECT_NE(*first, *second);

    device->waitIdle();
    const auto reused = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(reused) << reused.error().message();
    EXPECT_EQ(*reused, *first);
}

TEST_F(MetalFrameDepth, ReplacesAnUnusedSizeWithinTheSharedTableLimit) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 1;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);

    const auto first = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(first) << first.error().message();
    device->waitIdle();

    const auto replacement = recordDepthFrame(*device, wideDepth);
    ASSERT_TRUE(replacement) << replacement.error().message();
    EXPECT_EQ(replacement->id, first->id);
    EXPECT_NE(*replacement, *first);
    EXPECT_FALSE(device->validateResources({.textures = {*first}}));
}

TEST_F(MetalFrameDepth, KeepsOnlyAllocationsUsedByTheLatestRecording) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 2;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    std::array<TextureHandle, 2> handles;
    const auto frame =
        device->trySubmitFrame([&](auto& recorder) -> Result<void> {
            for (u64 i = 0; const auto description : {smallDepth, wideDepth}) {
                const auto depth =
                    recorder.acquireSampledDepthTexture(description);
                if (not depth) {
                    return Error::unexpected(depth.error());
                }
                handles[i++] = *depth;
            }
            return {};
        });
    ASSERT_TRUE(frame) << frame.error().message();
    EXPECT_NE(handles.front(), handles.back());

    device->waitIdle();
    const auto reused = recordDepthFrame(*device, wideDepth);
    ASSERT_TRUE(reused) << reused.error().message();
    EXPECT_EQ(*reused, handles.back());
    EXPECT_FALSE(device->validateResources({.textures = {handles.front()}}));
}

TEST_F(MetalFrameDepth, ExhaustionReleasesTheFailedFrameAndItsTextures) {
    Config config;
    config.renderer.maxFramesInFlight = 1;
    config.renderer.maxTextures = 1;
    std::unique_ptr<RenderDevice> device = MetalDevice::create(config);
    TextureHandle acquired;
    const auto frame =
        device->trySubmitFrame([&](auto& recorder) -> Result<void> {
            const auto depth = recorder.acquireSampledDepthTexture(smallDepth);
            if (not depth) {
                return Error::unexpected(depth.error());
            }
            acquired = *depth;
            const auto second = recorder.acquireSampledDepthTexture(smallDepth);
            if (not second) {
                return Error::unexpected(second.error());
            }
            return {};
        });
    ASSERT_FALSE(frame);
    EXPECT_EQ(frame.error().message(), "Texture table is full");
    EXPECT_TRUE(acquired.valid());
    EXPECT_FALSE(device->validateResources({.textures = {acquired}}));

    const auto retry = recordDepthFrame(*device, smallDepth);
    ASSERT_TRUE(retry) << retry.error().message();
    EXPECT_NE(*retry, acquired);
}

TEST_F(MetalFrameDepth, DestroysCachedTextureHandlesWithTheCache) {
    MetalContext context;
    MetalResourcePool resources{{}, context};
    TextureHandle handle;
    {
        MetalFrameDepthTextures cache{resources};
        const auto depth = cache.acquire(smallDepth);
        ASSERT_TRUE(depth) << depth.error().message();
        handle = *depth;
        cache.finishRecording();
        EXPECT_NE(resources.getTexture(handle), nullptr);
    }
    EXPECT_EQ(resources.getTexture(handle), nullptr);
}

}  // namespace
