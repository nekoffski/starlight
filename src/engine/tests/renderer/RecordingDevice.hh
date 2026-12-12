#pragma once

#include <gtest/gtest.h>

#include <unordered_set>
#include <utility>
#include <vector>

#include "starlight/renderer/rhi/RenderDevice.hh"
#include "starlight/renderer/rhi/RenderPassRecorder.hh"

namespace sl::test {

class BusyDevice : public sl::RenderDevice {
   public:
    bool alive{true};
    bool busy{true};
    std::vector<std::string> events;
    sl::ShaderHandle shader{7, 2};
    sl::ShaderDescription shaderDescription;
    sl::ShaderResourceKind textureKind{sl::ShaderResourceKind::colorTexture};
    std::unordered_set<sl::SurfaceHandle> surfaces{{0}, {1}};
    sl::u32 nextSurfaceId{2};
    sl::u32 nextBufferId{0};

    sl::Result<void> trySubmitFrame(RecordFrame) override {
        EXPECT_TRUE(alive);
        if (std::exchange(busy, false)) {
            events.push_back("busy");
            return sl::Error::unexpected(
                sl::ErrorCode::tooManyFramesInFlight, "busy"
            );
        }
        events.push_back("submit");
        return {};
    }
    void waitIdle() override { events.push_back("idle"); }
    void destroyTexture(sl::TextureHandle) override {
        events.push_back("destroy");
        alive = false;
    }
    sl::Result<sl::ShaderResourceKind> sampledTextureKind(
        sl::TextureHandle
    ) const override {
        return textureKind;
    }
    sl::Result<void> validateResources(
        const sl::ShaderResourceDependencies&
    ) const override {
        if (not alive) {
            return sl::Error::unexpected(
                kc::ErrorCode::invalidArgument, "released"
            );
        }
        return {};
    }
    sl::Result<sl::SurfaceHandle> attachSurface(
        std::shared_ptr<sl::RenderSurfaceProvider>
    ) override {
        const sl::SurfaceHandle handle{nextSurfaceId++};
        surfaces.insert(handle);
        return handle;
    }
    bool hasSurface(sl::SurfaceHandle handle) const override {
        return surfaces.contains(handle);
    }
    void destroySurface(sl::SurfaceHandle handle) override {
        surfaces.erase(handle);
        events.push_back("destroy surface");
    }
    sl::Result<sl::ShaderHandle> createShader(
        const sl::ShaderDescription&
    ) override {
        return sl::ShaderHandle{};
    }
    void destroyShader(sl::ShaderHandle) override {}
    const sl::ShaderDescription* getShaderDescription(
        sl::ShaderHandle handle
    ) const override {
        return handle == shader ? &shaderDescription : nullptr;
    }
    sl::Result<sl::GraphicsPipelineHandle> createGraphicsPipeline(
        const sl::GraphicsPipelineDescription&
    ) override {
        return sl::GraphicsPipelineHandle{};
    }
    void destroyGraphicsPipeline(sl::GraphicsPipelineHandle) override {}
    sl::Result<sl::DeviceBufferHandle> createBuffer(
        const sl::DeviceBufferDescription&
    ) override {
        return sl::DeviceBufferHandle{nextBufferId++};
    }
    void destroyBuffer(sl::DeviceBufferHandle) override {}
    sl::Result<sl::TextureHandle> createDepthTexture(
        const sl::DepthTextureDescription&
    ) override {
        return sl::TextureHandle{0};
    }
    sl::Result<sl::TextureHandle> createTexture(
        const sl::TextureUploadData&
    ) override {
        return sl::TextureHandle{0};
    }
    sl::Result<sl::SamplerHandle> createSampler(
        const sl::SamplerDescription&
    ) override {
        return sl::SamplerHandle{0};
    }
    void destroySampler(sl::SamplerHandle) override {
        events.push_back("destroy sampler");
    }
};

class CapturedFrame : public sl::RenderPassRecorder,
                      public sl::RenderPassEncoder {
   public:
    std::vector<std::vector<sl::ShaderParameterBlock>> bindings;
    std::vector<sl::ShaderResourceDependencies> sampledResources;
    std::vector<sl::RenderTarget> targets;
    std::vector<sl::ColorTextureDescription> colorAcquisitions;
    std::vector<sl::DepthTextureDescription> depthAcquisitions;
    std::vector<sl::DepthAttachment> depthAttachments;
    sl::TextureHandle frameColorTexture{27, 4};
    sl::TextureHandle frameDepthTexture{19, 3};
    sl::Opt<sl::RenderTarget> unavailableTarget;
    sl::Opt<sl::Vec2u> drawableSize;
    std::vector<sl::SurfaceHandle> drawableAcquisitions;
    sl::Error parameterError;
    bool pipelineBound{false};
    size_t indexedDraws{0};

    sl::Result<sl::Vec2u> acquireDrawableSize(
        sl::SurfaceHandle surface
    ) override {
        drawableAcquisitions.push_back(surface);
        if (drawableSize) {
            return *drawableSize;
        }
        return sl::Error::unexpected(
            sl::ErrorCode::renderSurfaceNotDrawable, "No drawable"
        );
    }

    sl::Result<sl::TextureHandle> acquireSampledDepthTexture(
        const sl::DepthTextureDescription& description
    ) override {
        const auto id =
            frameDepthTexture.id + sl::u32(depthAcquisitions.size());
        depthAcquisitions.push_back(description);
        return sl::TextureHandle{id, frameDepthTexture.generation};
    }

    sl::Result<sl::TextureHandle> acquireSampledColorTexture(
        const sl::ColorTextureDescription& description
    ) override {
        const auto id =
            frameColorTexture.id + sl::u32(colorAcquisitions.size());
        colorAcquisitions.push_back(description);
        return sl::TextureHandle{id, frameColorTexture.generation};
    }

    sl::Result<void> renderPass(
        const sl::RenderPassDescription& description,
        const sl::RenderPassCallback& record
    ) override {
        pipelineBound = false;
        if (not description.colorAttachments.empty()) {
            targets.push_back(description.colorAttachments.front().target);
            if (unavailableTarget && targets.back() == *unavailableTarget) {
                return sl::Error::unexpected(
                    sl::ErrorCode::renderSurfaceNotDrawable,
                    "Target is unavailable"
                );
            }
        }
        if (description.depthAttachment) {
            depthAttachments.push_back(*description.depthAttachment);
        }
        return record(*this);
    }
    sl::Result<sl::AttachmentFormats> attachmentFormats() const override {
        return sl::AttachmentFormats{
            .color = sl::TextureFormat::bgra8unorm,
            .depth = sl::DepthFormat::depth32float,
        };
    }
    sl::Result<void> setPipeline(sl::GraphicsPipelineHandle) override {
        pipelineBound = true;
        return {};
    }
    sl::Result<void> setVertexBuffer(const sl::DeviceBufferSlice&) override {
        return {};
    }
    sl::Result<void> setIndexBuffer(const sl::DeviceBufferSlice&) override {
        return {};
    }
    sl::Result<void> setShaderParameters(
        std::span<const sl::ShaderParameterBlock> parameters,
        const sl::ShaderResourceDependencies& resources
    ) override {
        EXPECT_TRUE(pipelineBound);
        bindings.emplace_back(parameters.begin(), parameters.end());
        sampledResources.push_back(resources);
        if (parameterError.valid()) {
            return sl::Error::unexpected(parameterError);
        }
        return {};
    }
    sl::Result<void> draw(sl::u32) override { return {}; }
    sl::Result<void> drawIndexed(const sl::IndexedDrawDescription&) override {
        ++indexedDraws;
        return {};
    }
};

class RecordingDevice : public BusyDevice {
   public:
    explicit RecordingDevice() {
        shaderDescription.vertexInputs = sl::ShaderVertexInputs{};
    }

    CapturedFrame frame;
    sl::Error recordingError;
    size_t busyAttempts{0};

    sl::Result<void> trySubmitFrame(RecordFrame record) override {
        EXPECT_TRUE(alive);
        if (busyAttempts > 0) {
            --busyAttempts;
            events.push_back("busy");
            return sl::Error::unexpected(
                sl::ErrorCode::tooManyFramesInFlight, "busy"
            );
        }

        recordingError.reset();
        const auto r = record(frame);
        if (r) {
            events.push_back("submit");
        } else {
            recordingError = r.error();
        }
        return r;
    }
};

}  // namespace sl::test
