#include "MetalRenderPass.hh"

#include <algorithm>
#include <kcore/Pipeline.hh>

namespace sl {
namespace {

Result<u32> claimShaderBufferBinding(u64 binding, u32 bindingMask) {
    if (binding >= metalVertexBufferIndex) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader buffer binding {} is reserved or out of range", binding
        );
    }

    const u32 bindingBit = 1u << binding;
    if (bindingMask & bindingBit) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader buffer binding {} is already in use", binding
        );
    }

    return bindingMask | bindingBit;
}

Result<u32> bindUniforms(
    MTL::RenderCommandEncoder& encoder, std::span<const ShaderUniform> uniforms,
    std::span<const ShaderParameterBlock> parameters
) {
    if (parameters.size() != uniforms.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader parameter block count does not match reflection"
        );
    }

    u32 bindingMask = 0;
    for (const auto& uniform : uniforms) {
        const auto parameter = std::ranges::find(
            parameters, uniform.name, &ShaderParameterBlock::name
        );
        const bool matchingParameter = parameter != parameters.end() &&
                                       parameter->bytes.size() == uniform.size;
        const bool supportedSize =
            uniform.size > 0 && uniform.size <= metalMaxInlineBufferSize;

        if (not matchingParameter || not supportedSize) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid shader parameter block: {}", uniform.name
            );
        }

        const auto claimed =
            claimShaderBufferBinding(uniform.binding, bindingMask);
        if (not claimed) {
            return Error::unexpected(claimed.error());
        }
        bindingMask = *claimed;

        encoder.setVertexBytes(
            parameter->bytes.data(), parameter->bytes.size(), uniform.binding
        );
        encoder.setFragmentBytes(
            parameter->bytes.data(), parameter->bytes.size(), uniform.binding
        );
    }
    return bindingMask;
}

Result<void> storeResourceId(
    Bytes& bytes, const ShaderResourceArray& array, u32 index,
    MTL::ResourceID id
) {
    if (index >= array.count) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Resource index exceeds shader table capacity"
        );
    }

    const auto offset = array.offset + index * array.stride;
    std::memcpy(bytes.data() + offset, &id, sizeof(id));
    return {};
}

Result<ShaderResourceKind> textureResourceKind(const MTL::Texture& texture) {
    const auto shape = texture.textureType();
    const bool depth = texture.pixelFormat() == MTL::PixelFormatDepth32Float;
    if (shape == MTL::TextureType2D) {
        return depth ? ShaderResourceKind::depthTexture
                     : ShaderResourceKind::colorTexture;
    }
    if (shape == MTL::TextureTypeCube && depth) {
        return ShaderResourceKind::depthCube;
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument,
        "Unsupported indexed texture format or shape"
    );
}

Result<void> encodeResourceArray(
    Bytes& bytes, const ShaderResourceArray& array,
    MetalResourcePool& resourcePool,
    const ShaderResourceDependencies& dependencies,
    MTL::RenderCommandEncoder& encoder
) {
    if (array.kind == ShaderResourceKind::sampler) {
        for (auto sampler : dependencies.samplers) {
            auto* resource = resourcePool.getSampler(sampler);
            const auto stored = storeResourceId(
                bytes, array, sampler.id, resource->gpuResourceID()
            );
            if (not stored) {
                return stored;
            }
        }
        return {};
    }

    for (auto texture : dependencies.textures) {
        auto* resource = resourcePool.getTexture(texture);
        const auto kind = textureResourceKind(*resource);
        if (not kind) {
            return Error::unexpected(kind.error());
        }
        if (*kind != array.kind) {
            continue;
        }

        const auto stored = storeResourceId(
            bytes, array, texture.id, resource->gpuResourceID()
        );
        if (not stored) {
            return stored;
        }

        encoder.useResource(
            resource, MTL::ResourceUsageRead,
            MTL::RenderStageVertex | MTL::RenderStageFragment
        );
    }

    return {};
}

Result<Bytes> buildResourceTable(
    const ShaderResourceTable& table, MetalResourcePool& resourcePool,
    const ShaderResourceDependencies& dependencies,
    MTL::RenderCommandEncoder& encoder
) {
    // Snapshot tables so new uploads cannot mutate in-flight bindings.
    Bytes bytes(table.size);
    for (const auto& array : table.arrays) {
        const bool supportedCount =
            array.count > 0 && array.count <= resourceTableCapacity;
        const bool validStride = array.stride == sizeof(MTL::ResourceID);
        const u64 arrayEnd =
            u64(array.offset) + u64(array.count) * array.stride;
        const bool withinTable = arrayEnd <= bytes.size();

        if (not supportedCount || not validStride || not withinTable) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Invalid Metal resource array layout"
            );
        }

        const auto encoded = encodeResourceArray(
            bytes, array, resourcePool, dependencies, encoder
        );
        if (not encoded) {
            return Error::unexpected(encoded.error());
        }
    }
    return bytes;
}

Result<void> bindResourceTables(
    MTL::RenderCommandEncoder& encoder, MetalResourcePool& resourcePool,
    std::span<const ShaderResourceTable> tables,
    const ShaderResourceDependencies& dependencies, u32 bindingMask
) {
    for (const auto& table : tables) {
        const bool supportedSize =
            table.size > 0 && table.size <= metalMaxInlineBufferSize;
        if (not supportedSize) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unsupported Metal resource table layout"
            );
        }

        const auto claimed =
            claimShaderBufferBinding(table.binding, bindingMask);
        if (not claimed) {
            return Error::unexpected(claimed.error());
        }
        bindingMask = *claimed;

        const auto bytes =
            buildResourceTable(table, resourcePool, dependencies, encoder);
        if (not bytes) {
            return Error::unexpected(bytes.error());
        }

        encoder.setVertexBytes(bytes->data(), bytes->size(), table.binding);
        encoder.setFragmentBytes(bytes->data(), bytes->size(), table.binding);
    }
    return {};
}

Result<AttachmentFormats> resolveAttachmentFormats(
    const MTL::RenderPassDescriptor& pass
) {
    AttachmentFormats formats;
    for (u32 index = 0; index < metalMaxColorAttachments; ++index) {
        const auto* texture = pass.colorAttachments()->object(index)->texture();
        if (not texture) {
            continue;
        }
        if (index != 0) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Pipelines support one color attachment at slot zero"
            );
        }
        switch (texture->pixelFormat()) {
            case MTL::PixelFormatBGRA8Unorm:
                formats.color = TextureFormat::bgra8unorm;
                break;
            case MTL::PixelFormatBGRA8Unorm_sRGB:
                formats.color = TextureFormat::bgra8unormSrgb;
                break;
            case MTL::PixelFormatRGBA8Unorm:
                formats.color = TextureFormat::rgba8unorm;
                break;
            case MTL::PixelFormatRGBA16Float:
                formats.color = TextureFormat::rgba16float;
                break;
            default:
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Unsupported color attachment format"
                );
        }
    }
    if (const auto* depth = pass.depthAttachment()->texture()) {
        if (depth->pixelFormat() != MTL::PixelFormatDepth32Float) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unsupported depth attachment format"
            );
        }
        formats.depth = DepthFormat::depth32float;
    }
    return formats;
}

}  // namespace

MetalRenderPassEncoder::MetalRenderPassEncoder(
    MetalResourcePool& resourcePool, MTL::RenderCommandEncoder* encoder,
    const MTL::RenderPassDescriptor& pass, Opt<TextureHandle> depthTexture
)
    : m_resourcePool(resourcePool),
      m_encoder(encoder),
      m_attachmentFormats(resolveAttachmentFormats(pass)),
      m_colorTexture(pass.colorAttachments()->object(0)->texture()),
      m_depthTexture(depthTexture) {}

MetalRenderPassEncoder::~MetalRenderPassEncoder() { m_encoder->endEncoding(); }

Result<void> MetalRenderPassEncoder::setPipeline(
    GraphicsPipelineHandle handle
) {
    auto* pipeline = m_resourcePool.getGraphicsPipeline(handle);
    if (not pipeline) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid graphics pipeline handle"
        );
    }

    if (not m_attachmentFormats) {
        return Error::unexpected(m_attachmentFormats.error());
    }
    if (pipeline->attachmentFormats() != *m_attachmentFormats) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Pipeline attachment formats do not match the pass"
        );
    }

    const auto shader = pipeline->shader();
    if (not m_resourcePool.getShader(shader)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Pipeline shader is unavailable"
        );
    }

    m_encoder->setRenderPipelineState(&pipeline->state());
    if (auto* depth = pipeline->depthState()) {
        m_encoder->setDepthStencilState(depth);
    }

    if (m_activeShader != shader) {
        m_activeShader = shader;
        m_parametersBound = false;
    }
    return {};
}

Result<void> MetalRenderPassEncoder::setShaderParameters(
    std::span<const ShaderParameterBlock> parameters,
    const ShaderResourceDependencies& dependencies
) {
    m_parametersBound = false;
    const auto* shader = m_resourcePool.getShader(m_activeShader);
    if (not shader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bind a pipeline before setting shader parameters"
        );
    }
    const auto& description = shader->description();

    const bool samplesDepthAttachment =
        m_depthTexture &&
        std::ranges::contains(dependencies.textures, *m_depthTexture);
    if (samplesDepthAttachment) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Cannot sample the active depth attachment"
        );
    }
    const bool samplesColorAttachment =
        m_colorTexture &&
        std::ranges::any_of(
            dependencies.textures, [this](TextureHandle handle) {
                return m_resourcePool.getTexture(handle) == m_colorTexture;
            }
        );
    if (samplesColorAttachment) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Cannot sample the active color attachment"
        );
    }

    const auto validateDependencies = [&] {
        return m_resourcePool.validateResources(dependencies);
    };
    const auto bindParameterBlocks = [&] {
        return bindUniforms(*m_encoder, description.uniforms, parameters);
    };
    const auto bindTables = [&](u32 bindingMask) {
        return bindResourceTables(
            *m_encoder, m_resourcePool, description.resourceTables,
            dependencies, bindingMask
        );
    };

    auto r = kc::startPipeline(validateDependencies)
                 .then(bindParameterBlocks)
                 .then(bindTables)
                 .result();
    m_parametersBound = r.has_value();
    return r;
}

Result<void> MetalRenderPassEncoder::validateDraw() const {
    if (not m_parametersBound) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bind shader parameters before drawing"
        );
    }
    return {};
}

Result<void> MetalRenderPassEncoder::draw(u32 vertexCount) {
    if (const auto r = validateDraw(); not r) {
        return r;
    }

    m_encoder->drawPrimitives(
        MTL::PrimitiveType::PrimitiveTypeTriangle, 0u, vertexCount, 1u
    );
    return {};
}

Result<void> MetalRenderPassEncoder::drawIndexed(
    const IndexedDrawDescription& draw
) {
    if (const auto r = validateDraw(); not r) {
        return r;
    }

    u64 indexBufferOffset = u64(draw.firstIndex) * sizeof(u32);
    MTL::Buffer* indexBuffer = nullptr;
    if (m_indexBuffer) {
        indexBuffer = &m_indexBuffer->buffer->handle();
        indexBufferOffset += m_indexBuffer->offset;
    }

    m_encoder->drawIndexedPrimitives(
        MTL::PrimitiveType::PrimitiveTypeTriangle, draw.indexCount,
        MTL::IndexType::IndexTypeUInt32, indexBuffer, indexBufferOffset,
        draw.instanceCount
    );
    return {};
}

Result<void> MetalRenderPassEncoder::setVertexBuffer(
    const DeviceBufferSlice& slice
) {
    auto* vertexBuffer = m_resourcePool.getBuffer(slice.handle);

    if (not vertexBuffer) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid vertex buffer handle"
        );
    }

    m_encoder->setVertexBuffer(
        &vertexBuffer->handle(), slice.offset, metalVertexBufferIndex
    );
    return {};
}

Result<void> MetalRenderPassEncoder::setIndexBuffer(
    const DeviceBufferSlice& slice
) {
    auto* indexBuffer = m_resourcePool.getBuffer(slice.handle);

    if (not indexBuffer) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid index buffer handle"
        );
    }

    m_indexBuffer.emplace(indexBuffer, slice.offset);
    return {};
}

MTL::LoadAction toMetal(LoadOp op) {
    switch (op) {
        case LoadOp::load:
            return MTL::LoadActionLoad;
        case LoadOp::clear:
            return MTL::LoadActionClear;
        default:
            return MTL::LoadActionDontCare;
    }
}

MTL::StoreAction toMetal(StoreOp op) {
    switch (op) {
        case StoreOp::store:
            return MTL::StoreActionStore;
        default:
            return MTL::StoreActionDontCare;
    }
}

}  // namespace sl
