#include "MetalGraphicsPipeline.hh"

#include <kcore/Functional.hh>

namespace sl {
namespace {

MTL::PixelFormat toMetalColorAttachment(TextureFormat format) {
    switch (format) {
        case TextureFormat::bgra8unorm:
            return MTL::PixelFormatBGRA8Unorm;
        case TextureFormat::bgra8unormSrgb:
            return MTL::PixelFormatBGRA8Unorm_sRGB;
        case TextureFormat::rgba16float:
            return MTL::PixelFormatRGBA16Float;
        default:
            return MTL::PixelFormatInvalid;
    }
}

MTL::CompareFunction toMetal(DepthCompare compare) {
    switch (compare) {
        case DepthCompare::never:
            return MTL::CompareFunctionNever;
        case DepthCompare::less:
            return MTL::CompareFunctionLess;
        case DepthCompare::equal:
            return MTL::CompareFunctionEqual;
        case DepthCompare::lessEqual:
            return MTL::CompareFunctionLessEqual;
        case DepthCompare::greater:
            return MTL::CompareFunctionGreater;
        case DepthCompare::notEqual:
            return MTL::CompareFunctionNotEqual;
        case DepthCompare::greaterEqual:
            return MTL::CompareFunctionGreaterEqual;
        case DepthCompare::always:
            return MTL::CompareFunctionAlways;
    }
    log::panic("Invalid depth comparison");
}

}  // namespace

Result<NS::SharedPtr<MTL::VertexDescriptor>> createMetalVertexDescriptor(
    const VertexLayout& layoutDescription
) {
    const auto r = validateVertexLayout(layoutDescription);
    if (not r) {
        return Error::unexpected(r.error());
    }
    auto layout = NS::TransferPtr(MTL::VertexDescriptor::alloc()->init());
    for (const auto& input : layoutDescription.attributes) {
        const auto format = toMetal(input.type);
        if (not format) {
            return Error::unexpected(format.error());
        }
        auto* attribute = layout->attributes()->object(input.location);

        attribute->setFormat(*format);
        attribute->setOffset(input.offset);
        attribute->setBufferIndex(metalVertexBufferIndex);
    }

    layout->layouts()
        ->object(metalVertexBufferIndex)
        ->setStride(layoutDescription.stride);
    return layout;
}

Result<std::unique_ptr<MetalGraphicsPipeline>> MetalGraphicsPipeline::create(
    MetalContext& ctx, MetalShader& shader,
    const GraphicsPipelineDescription& description
) {
    const auto& formats = description.attachmentFormats;
    const auto colorFormat = formats.color
                                 ? toMetalColorAttachment(*formats.color)
                                 : MTL::PixelFormatInvalid;
    if (formats.color && colorFormat == MTL::PixelFormatInvalid) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unsupported texture format"
        );
    }

    if (not formats.color && not formats.depth) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Pipeline requires a color or depth attachment"
        );
    }

    auto* vertexStage = shader.function(ShaderStage::vertex);
    auto* fragmentStage =
        formats.color ? shader.function(ShaderStage::fragment) : nullptr;
    if (not vertexStage || (formats.color && not fragmentStage)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Missing shader stage required by the pipeline"
        );
    }

    auto* pool = NS::AutoreleasePool::alloc()->init();
    KCORE_DEFER { pool->release(); };

    auto* descriptor = MTL::RenderPipelineDescriptor::alloc()->init();
    KCORE_DEFER { descriptor->release(); };

    descriptor->setVertexFunction(vertexStage);
    descriptor->setFragmentFunction(fragmentStage);

    const auto& inputs = shader.description().vertexInputs;
    if (not inputs) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Shader does not declare vertex inputs"
        );
    }
    const auto r =
        validateVertexCompatibility(description.vertexLayout, *inputs);
    if (not r) {
        return Error::unexpected(r.error());
    }
    const auto layout = createMetalVertexDescriptor(description.vertexLayout);
    if (not layout) {
        return Error::unexpected(layout.error());
    }

    descriptor->setVertexDescriptor(layout->get());
    if (formats.color) {
        descriptor->colorAttachments()->object(0)->setPixelFormat(colorFormat);
    }

    auto depthState = createDepthState(ctx, description.depth, formats.depth);
    if (not depthState) {
        return Error::unexpected(depthState.error());
    }
    if (formats.depth) {
        descriptor->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);
    }

    NS::Error* error = nullptr;
    auto pipelineState = NS::TransferPtr(
        ctx.device().newRenderPipelineState(descriptor, &error)
    );
    if (not pipelineState) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create render pipeline state: {}",
            parseMetalError(error)
        );
    }

    return std::make_unique<MetalGraphicsPipeline>(
        std::move(pipelineState), std::move(*depthState), formats,
        description.shader, Guard{}
    );
}

Result<NS::SharedPtr<MTL::DepthStencilState>>
MetalGraphicsPipeline::createDepthState(
    MetalContext& ctx, const DepthState& stateDescription,
    Opt<DepthFormat> attachmentFormat
) {
    const auto r = stateDescription.validate(attachmentFormat);
    if (not r) {
        return Error::unexpected(r.error());
    }
    if (not attachmentFormat) {
        return NS::SharedPtr<MTL::DepthStencilState>{};
    }

    auto description =
        NS::TransferPtr(MTL::DepthStencilDescriptor::alloc()->init());
    description->setDepthCompareFunction(toMetal(stateDescription.compare));
    description->setDepthWriteEnabled(stateDescription.writeEnabled);

    auto state =
        NS::TransferPtr(ctx.device().newDepthStencilState(description.get()));
    if (not state) {
        return Error::unexpected(
            ErrorCode::metalError, "Failed to create depth state"
        );
    }
    return state;
}

MetalGraphicsPipeline::MetalGraphicsPipeline(
    NS::SharedPtr<MTL::RenderPipelineState> pipelineState,
    NS::SharedPtr<MTL::DepthStencilState> depthState,
    AttachmentFormats attachmentFormats, ShaderHandle shader, Guard
)
    : m_pipelineState(std::move(pipelineState)),
      m_depthState(std::move(depthState)),
      m_attachmentFormats(attachmentFormats),
      m_shader(shader) {}

MTL::RenderPipelineState& MetalGraphicsPipeline::state() {
    return *m_pipelineState.get();
}

}  // namespace sl
