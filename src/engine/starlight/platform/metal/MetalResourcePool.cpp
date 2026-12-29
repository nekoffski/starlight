#include "MetalResourcePool.hh"

#include <CoreGraphics/CGColorSpace.h>

namespace sl {
namespace {

bool validTextureSize(u64 width, u64 height) {
    return width > 0 && height > 0 && width <= maxTextureDimension2D &&
           height <= maxTextureDimension2D;
}

Result<NS::SharedPtr<MTL::Texture>> allocateDepthTexture(
    MTL::Device& device, const DepthTextureDescription& depth,
    MTL::TextureUsage usage
) {
    constexpr auto format = MTL::PixelFormatDepth32Float;
    auto* description = depth.shape == TextureShape::cube
                            ? MTL::TextureDescriptor::textureCubeDescriptor(
                                  format, depth.width, false
                              )
                            : MTL::TextureDescriptor::texture2DDescriptor(
                                  format, depth.width, depth.height, false
                              );
    description->setStorageMode(MTL::StorageModePrivate);
    description->setUsage(usage);
    description->setHazardTrackingMode(MTL::HazardTrackingModeTracked);
    auto texture = NS::TransferPtr(device.newTexture(description));
    if (not texture) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create depth texture"
        );
    }
    return texture;
}

}  // namespace

MetalResourcePool::MetalResourcePool(const Config& config, MetalContext& ctx)
    : m_maxTextures(
          std::min<u32>(config.renderer.maxTextures, resourceTableCapacity)
      ),
      m_ctx(ctx) {}

Result<SurfaceHandle> MetalResourcePool::attachSurface(
    std::shared_ptr<RenderSurfaceProvider> provider
) {
    auto metalProvider =
        std::dynamic_pointer_cast<MetalRenderSurfaceProvider>(provider);

    if (not metalProvider) {
        return Error::unexpected(
            ErrorCode::backendMismatch,
            "Provider is not a MetalRenderSurfaceProvider"
        );
    }

    const auto colorSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (not colorSpace) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create sRGB display color space"
        );
    }

    auto* layer = metalProvider->getLayer();
    layer->setDevice(&m_ctx.device());
    layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm_sRGB);
    layer->setColorspace(colorSpace);
    CGColorSpaceRelease(colorSpace);

    SurfaceHandle handle{m_idAllocator.acquire<SurfaceHandle>()};

    m_surfaces.emplace(
        std::make_pair(handle, SurfaceWrapper{layer, metalProvider})
    );

    return handle;
}

CA::MetalLayer* MetalResourcePool::getSurface(SurfaceHandle handle) const {
    if (auto it = m_surfaces.find(handle); it != m_surfaces.end()) {
        return it->second.surface;
    }
    return nullptr;
}

void MetalResourcePool::destroySurface(SurfaceHandle handle) {
    m_surfaces.erase(handle);
}

Result<MTL::Texture*> MetalResourcePool::acquireDepthTexture(
    SurfaceHandle surface, u64 width, u64 height
) {
    const auto found = m_surfaces.find(surface);
    if (found == m_surfaces.end() || not validTextureSize(width, height)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth target"
        );
    }
    auto& cached = found->second.depthTexture;
    if (cached && cached->width() == width && cached->height() == height) {
        return cached.get();
    }
    auto texture = allocateDepthTexture(
        m_ctx.device(), {.width = u32(width), .height = u32(height)},
        MTL::TextureUsageRenderTarget
    );
    if (not texture) {
        return Error::unexpected(texture.error());
    }
    cached = std::move(*texture);
    return cached.get();
}

Result<ShaderHandle> MetalResourcePool::createShader(
    const ShaderDescription& description
) {
    auto maybeShader = MetalShader::create(m_ctx, description);
    if (not maybeShader) {
        return Error::unexpected(maybeShader.error());
    }

    return registerShader(std::move(*maybeShader));
}

ShaderHandle MetalResourcePool::registerShader(
    std::unique_ptr<MetalShader> shader
) {
    log::expect(shader != nullptr, "Cannot register a null Metal shader");

    const ShaderHandle handle{m_idAllocator.acquire<ShaderHandle>()};
    m_shaders.emplace(handle, std::move(shader));
    return handle;
}

void MetalResourcePool::destroyShader(ShaderHandle handle) {
    m_shaders.erase(handle);
}

Result<GraphicsPipelineHandle> MetalResourcePool::createGraphicsPipeline(
    const GraphicsPipelineDescription& description
) {
    auto shader = getShader(description.shader);

    if (not shader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid shader handle"
        );
    }

    auto maybePipeline =
        MetalGraphicsPipeline::create(m_ctx, *shader, description);

    if (not maybePipeline) {
        return Error::unexpected(maybePipeline.error());
    }

    GraphicsPipelineHandle handle{
        m_idAllocator.acquire<GraphicsPipelineHandle>()
    };
    m_graphicsPipelines.emplace(
        std::make_pair(handle, std::move(maybePipeline.value()))
    );
    return handle;
}

void MetalResourcePool::destroyGraphicsPipeline(GraphicsPipelineHandle handle) {
    m_graphicsPipelines.erase(handle);
}

MetalGraphicsPipeline* MetalResourcePool::getGraphicsPipeline(
    GraphicsPipelineHandle handle
) {
    if (auto it = m_graphicsPipelines.find(handle);
        it != m_graphicsPipelines.end()) {
        return it->second.get();
    }
    return nullptr;
}

Result<DeviceBufferHandle> MetalResourcePool::createBuffer(
    const DeviceBufferDescription& description
) {
    auto maybeBuffer = MetalBuffer::create(m_ctx, description);

    if (not maybeBuffer) {
        return Error::unexpected(maybeBuffer.error());
    }

    DeviceBufferHandle handle{m_idAllocator.acquire<DeviceBufferHandle>()};
    m_buffers.emplace(std::make_pair(handle, std::move(maybeBuffer.value())));
    return handle;
}

void MetalResourcePool::destroyBuffer(DeviceBufferHandle handle) {
    m_buffers.erase(handle);
}

MetalBuffer* MetalResourcePool::getBuffer(DeviceBufferHandle handle) {
    if (auto it = m_buffers.find(handle); it != m_buffers.end()) {
        return it->second.get();
    }
    return nullptr;
}

Result<TextureHandle> MetalResourcePool::createTexture(
    const TextureUploadData& data
) {
    const auto layout = data.layout();
    if (not layout) {
        return Error::unexpected(layout.error());
    }
    const auto handle = availableTextureHandle();
    if (not handle) {
        return Error::unexpected(handle.error());
    }

    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const bool cube = data.shape == TextureShape::cube;
    const auto format = data.format == TextureFormat::rgba8unormSrgb
                            ? MTL::PixelFormatRGBA8Unorm_sRGB
                            : MTL::PixelFormatRGBA8Unorm;
    auto* descriptor = cube ? MTL::TextureDescriptor::textureCubeDescriptor(
                                  MTL::PixelFormatRGBA16Float, data.width, false
                              )
                            : MTL::TextureDescriptor::texture2DDescriptor(
                                  format, data.width, data.height, false
                              );
    descriptor->setMipmapLevelCount(data.mipLevels);
    const auto storageMode = m_ctx.device().hasUnifiedMemory()
                                 ? MTL::StorageModeShared
                                 : MTL::StorageModeManaged;
    descriptor->setStorageMode(storageMode);
    descriptor->setUsage(MTL::TextureUsageShaderRead);
    auto texture = NS::TransferPtr(m_ctx.device().newTexture(descriptor));
    if (not texture) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create texture"
        );
    }
    auto level = *layout;
    for (u32 mip = 0; mip < data.mipLevels; ++mip) {
        const MTL::Region region{0, 0, data.width >> mip, data.height >> mip};
        for (u32 slice = 0; slice < level.sliceCount; ++slice) {
            const auto offset = level.offset + slice * level.bytesPerSlice;
            texture->replaceRegion(
                region, mip, slice, data.pixels.data() + offset,
                level.bytesPerRow, 0
            );
        }
        level = level.nextLevel();
    }
    m_textures[handle->id].resource = std::move(texture);
    return handle;
}

Result<TextureHandle> MetalResourcePool::availableTextureHandle() const {
    if (not m_ctx.device().supportsFamily(MTL::GPUFamilyMetal3)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Indexed textures require a Metal 3 device"
        );
    }
    for (u32 i = 0; i < m_maxTextures; ++i) {
        if (not m_textures[i].resource) {
            return TextureHandle{i, m_textures[i].generation};
        }
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Texture table is full"
    );
}

Result<TextureHandle> MetalResourcePool::createDepthTexture(
    const DepthTextureDescription& description
) {
    if (const auto r = description.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const auto handle = availableTextureHandle();
    if (not handle) {
        return Error::unexpected(handle.error());
    }
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto texture = allocateDepthTexture(
        m_ctx.device(), description,
        MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead
    );
    if (not texture) {
        return Error::unexpected(texture.error());
    }
    m_textures[handle->id].resource = std::move(*texture);
    return handle;
}

Result<TextureHandle> MetalResourcePool::createColorTexture(
    const ColorTextureDescription& description
) {
    if (const auto r = description.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const auto handle = availableTextureHandle();
    if (not handle) {
        return Error::unexpected(handle.error());
    }

    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto* descriptor = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA16Float, description.width, description.height,
        false
    );
    descriptor->setStorageMode(MTL::StorageModePrivate);
    descriptor->setUsage(
        MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead
    );
    descriptor->setHazardTrackingMode(MTL::HazardTrackingModeTracked);
    auto texture = NS::TransferPtr(m_ctx.device().newTexture(descriptor));
    if (not texture) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create color texture"
        );
    }

    m_textures[handle->id].resource = std::move(texture);
    return handle;
}

MTL::Texture* MetalResourcePool::getTexture(TextureHandle handle) const {
    if (handle.id >= m_textures.size()) {
        return nullptr;
    }
    const auto& entry = m_textures[handle.id];
    return handle.generation == entry.generation ? entry.resource.get()
                                                 : nullptr;
}

Result<ShaderResourceKind> MetalResourcePool::sampledTextureKind(
    TextureHandle handle
) const {
    const auto* texture = getTexture(handle);
    if (not texture) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid texture dependency"
        );
    }
    return sampledTextureKind(*texture);
}

Result<ShaderResourceKind> MetalResourcePool::sampledTextureKind(
    const MTL::Texture& texture
) {
    const bool depth = texture.pixelFormat() == MTL::PixelFormatDepth32Float;
    switch (texture.textureType()) {
        case MTL::TextureType2D:
            return depth ? ShaderResourceKind::depthTexture
                         : ShaderResourceKind::colorTexture;
        case MTL::TextureTypeCube:
            return depth ? ShaderResourceKind::depthCube
                         : ShaderResourceKind::colorCube;
        default:
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Unsupported indexed texture format or shape"
            );
    }
}

void MetalResourcePool::destroyTexture(TextureHandle handle) {
    if (getTexture(handle)) {
        m_textures[handle.id].resource.reset();
        ++m_textures[handle.id].generation;
    }
}

Result<SamplerHandle> MetalResourcePool::createSampler(
    const SamplerDescription& description
) {
    if (not m_ctx.device().supportsFamily(MTL::GPUFamilyMetal3)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Indexed samplers require a Metal 3 device"
        );
    }
    const bool supportedFilter = description.filter == TextureFilter::nearest ||
                                 description.filter == TextureFilter::linear;
    const bool supportedAddressMode =
        description.addressMode == TextureAddressMode::repeat ||
        description.addressMode == TextureAddressMode::clampToEdge;

    if (not supportedFilter || not supportedAddressMode) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid sampler description"
        );
    }
    for (u32 index = 0; index < m_samplers.size(); ++index) {
        auto& entry = m_samplers[index];
        if (entry.resource) {
            continue;
        }
        auto descriptor =
            NS::TransferPtr(MTL::SamplerDescriptor::alloc()->init());
        const auto filter = description.filter == TextureFilter::nearest
                                ? MTL::SamplerMinMagFilterNearest
                                : MTL::SamplerMinMagFilterLinear;
        const auto address =
            description.addressMode == TextureAddressMode::repeat
                ? MTL::SamplerAddressModeRepeat
                : MTL::SamplerAddressModeClampToEdge;
        descriptor->setMinFilter(filter);
        descriptor->setMagFilter(filter);
        if (description.filter == TextureFilter::linear) {
            descriptor->setMipFilter(MTL::SamplerMipFilterLinear);
        }
        descriptor->setSAddressMode(address);
        descriptor->setTAddressMode(address);
        descriptor->setSupportArgumentBuffers(true);
        auto sampler =
            NS::TransferPtr(m_ctx.device().newSamplerState(descriptor.get()));
        if (not sampler) {
            return Error::unexpected(
                ErrorCode::metalError, "Failed to create sampler"
            );
        }
        entry.resource = std::move(sampler);
        return SamplerHandle{index, entry.generation};
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Sampler table is full"
    );
}

MTL::SamplerState* MetalResourcePool::getSampler(SamplerHandle handle) const {
    if (handle.id >= m_samplers.size()) {
        return nullptr;
    }
    const auto& entry = m_samplers[handle.id];
    return handle.generation == entry.generation ? entry.resource.get()
                                                 : nullptr;
}

void MetalResourcePool::destroySampler(SamplerHandle handle) {
    if (getSampler(handle)) {
        m_samplers[handle.id].resource.reset();
        ++m_samplers[handle.id].generation;
    }
}

Result<void> MetalResourcePool::validateResources(
    const ShaderResourceDependencies& resources
) const {
    for (auto handle : resources.textures) {
        if (not getTexture(handle)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid texture dependency"
            );
        }
    }
    for (auto handle : resources.samplers) {
        if (not getSampler(handle)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid sampler dependency"
            );
        }
    }
    return {};
}

}  // namespace sl
