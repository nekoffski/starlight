#pragma once

#include <atomic>
#include <kcore/runtime/ThreadSafeQueue.hh>
#include <memory>
#include <thread>
#include <variant>

#include "starlight/renderer/RendererCommand.hh"
#include "starlight/renderer/RendererCommandSubmitter.hh"
#include "starlight/renderer/RendererProxy.hh"

namespace sl::editor::test {

// Completes asset upload and release commands without a graphics backend.
class TestAssetRenderer final {
    using Queue = kc::ThreadSafeQueue<RendererCommand>;

   public:
    explicit TestAssetRenderer(u32 textureLimit = 64)
        : m_textureLimit(textureLimit), m_worker([this] {
              while (auto command = m_queue->pop()) {
                  std::visit(
                      [this](auto& value) { complete(value); }, *command
                  );
              }
          }) {}

    ~TestAssetRenderer() {
        m_queue->close();
        m_worker.join();
    }

    RendererProxy proxy() const {
        return RendererProxy{RendererCommandSubmitter{m_queue}};
    }
    void failNextPrimitive() { m_failPrimitive = true; }
    u32 textureCount() const { return m_textures; }
    u32 primitiveCount() const { return m_primitives; }
    void failNextSampler() { m_failSampler = true; }
    u32 samplerCount() const { return m_samplers; }
    u32 shaderCount() const { return m_shaders; }

   private:
    void complete(RendererCreateShader& command) {
        ++m_shaders;
        command.completion.set_value(ShaderHandle{++m_nextHandle});
    }
    void complete(RendererDestroyShader&) { --m_shaders; }
    void complete(RendererCreatePrimitive& command) {
        if (m_failPrimitive.exchange(false)) {
            command.completion.set_value(
                Error::unexpected(
                    ErrorCode::deviceOperationFailed,
                    "Injected primitive upload failure"
                )
            );
            return;
        }
        ++m_primitives;
        command.completion.set_value(PrimitiveHandle{++m_nextHandle});
    }
    void complete(RendererDestroyPrimitive&) { --m_primitives; }
    void complete(RendererCreateTexture& command) {
        if (m_textures >= m_textureLimit) {
            command.completion.set_value(
                Error::unexpected(
                    kc::ErrorCode::invalidArgument, "Texture table is full"
                )
            );
            return;
        }
        ++m_textures;
        command.completion.set_value(TextureHandle{++m_nextHandle});
    }
    void complete(RendererDestroyTexture&) { --m_textures; }
    void complete(RendererCreateSampler& command) {
        if (m_failSampler.exchange(false)) {
            command.completion.set_value(
                Error::unexpected(
                    ErrorCode::deviceOperationFailed, "Injected sampler failure"
                )
            );
            return;
        }
        ++m_samplers;
        command.completion.set_value(SamplerHandle{++m_nextHandle});
    }
    void complete(RendererDestroySampler&) { --m_samplers; }
    void complete(RendererFlushPendingFrames& command) {
        command.completion.set_value();
    }
    void complete(RendererNoop&) {}
    void complete(RendererAttachSurface& command) {
        command.completion.set_value(
            Error::unexpected(
                ErrorCode::notImplemented, "Test renderer has no surface"
            )
        );
    }
    void complete(RendererDetachSurface& command) {
        command.completion.set_value();
    }
    void complete(RendererSubmit& command) {
        command.completion.set_value(
            Error::unexpected(
                ErrorCode::notImplemented, "Test renderer cannot submit frames"
            )
        );
    }

    const u32 m_textureLimit;
    std::shared_ptr<Queue> m_queue{std::make_shared<Queue>()};
    std::atomic<bool> m_failPrimitive{false};
    std::atomic<bool> m_failSampler{false};
    std::atomic<u32> m_samplers{0};
    std::atomic<u32> m_shaders{0};
    std::atomic<u32> m_textures{0};
    std::atomic<u32> m_primitives{0};
    u32 m_nextHandle{0};
    std::jthread m_worker;
};

}  // namespace sl::editor::test
