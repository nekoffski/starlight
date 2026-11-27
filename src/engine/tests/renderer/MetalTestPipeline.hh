#pragma once

#include <array>
#include <cstring>

#include "starlight/math/Math.hh"
#include "starlight/platform/metal/MetalResourcePool.hh"

namespace sl::test {

inline VertexLayout fullscreenTriangleLayout() {
    return {
        .stride = sizeof(Vec2f),
        .attributes = {{0, ValueType::f32_2x1, 0}},
    };
}

inline Result<DeviceBufferHandle> uploadFullscreenTriangle(
    MetalResourcePool& resources
) {
    const std::array positions{Vec2f{-1, -1}, Vec2f{3, -1}, Vec2f{-1, 3}};
    Bytes bytes(sizeof(positions));
    std::memcpy(bytes.data(), positions.data(), bytes.size());
    return resources.createBuffer(
        {.usage = DeviceBufferUsage::vertexBuffer, .bytes = std::move(bytes)}
    );
}

inline Result<GraphicsPipelineHandle> createColorPipeline(
    MetalResourcePool& resources, const NS::SharedPtr<MTL::Library>& library,
    const ShaderDescription& description,
    const VertexLayout& layout = fullscreenTriangleLayout()
) {
    auto shader = MetalShader::create(library, description);
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    const auto handle = resources.registerShader(std::move(*shader));
    return resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::bgra8unorm},
        .shader = handle,
        .vertexLayout = layout,
    });
}

}  // namespace sl::test
