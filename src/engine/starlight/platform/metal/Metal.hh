#pragma once

#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <kcore/Concepts.hh>

#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"

namespace sl {

class MetalContext : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit MetalContext();
    ~MetalContext();

    MTL::Device& device();
    MTL::CommandQueue& commandQueue();

   private:
    MTL::Device* m_device{nullptr};
    MTL::CommandQueue* m_queue{nullptr};
};

// Reserve the last Metal buffer slot for geometry, away from Slang's low slots.
constexpr u32 metalVertexBufferIndex = 30;
constexpr u32 metalMaxInlineBufferSize = 4096;
constexpr u32 metalMaxColorAttachments = 8;

Str parseMetalError(NS::Error* error);
Result<MTL::VertexFormat> toMetal(ValueType type);

}  // namespace sl
