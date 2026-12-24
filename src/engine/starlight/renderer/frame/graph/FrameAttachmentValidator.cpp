#include "FrameAttachmentValidator.hh"

#include <algorithm>
#include <cmath>

namespace sl {
namespace {

Result<void> validateFrameColorDepth(
    const FramePassDescription& pass, const ColorTextureDescription& color,
    std::span<const DepthTextureDescription> depthTextures
) {
    if (not pass.depthAttachment) {
        return {};
    }
    const auto& depth = *pass.depthAttachment;
    const auto subresource = depth.frameSubresource();
    if (not subresource) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame color output cannot use surface depth"
        );
    }

    if (const auto r = depth.checkedFormat(depthTextures); not r) {
        return Error::unexpected(r.error());
    }
    const auto& texture = depthTextures[subresource->id.value];
    const bool matchingExtent =
        texture.width == color.width && texture.height == color.height;
    if (not matchingExtent) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth and color target sizes must match"
        );
    }
    return {};
}

}  // namespace

Opt<FrameDepthSubresource> PassDepth::frameSubresource() const {
    if (const auto* flat = std::get_if<Depth2D>(&target)) {
        return FrameDepthSubresource{.id = flat->id, .index = 0};
    }
    if (const auto* cube = std::get_if<CubeFaceDepth>(&target)) {
        return FrameDepthSubresource{.id = cube->id, .index = u32(cube->face)};
    }
    return {};
}

Result<DepthFormat> PassDepth::checkedFormat(
    std::span<const DepthTextureDescription> depthTextures
) const {
    const auto subresource = frameSubresource();
    if (not subresource) {
        return DepthFormat::depth32float;
    }
    const auto index = subresource->id.value;
    if (index >= depthTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Undeclared frame depth texture: {}", index
        );
    }
    if (not std::isfinite(clearDepth) || clearDepth < 0.0f ||
        clearDepth > 1.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth clear value"
        );
    }
    const auto& texture = depthTextures[index];
    const bool cube = std::holds_alternative<CubeFaceDepth>(target);
    const auto targetShape =
        cube ? TextureShape::cube : TextureShape::texture2D;
    if (texture.shape != targetShape) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth output shape mismatch: {}", index
        );
    }
    if (cube && subresource->index >= cubeFaceCount) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid frame depth cube face"
        );
    }
    const bool validStoreOp =
        storeOp == StoreOp::store || (not cube && storeOp == StoreOp::discard);
    if (not validStoreOp) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid frame depth store operation"
        );
    }
    if (const auto r = texture.validate(); not r) {
        return Error::unexpected(r.error());
    }
    return texture.format;
}

Result<void> FrameDepthRead::validate(
    std::span<const DepthTextureDescription> depthTextures
) const {
    const auto* element = std::get_if<DepthArrayElement>(&destination);
    const bool invalidElement =
        element && (element->index >= element->count ||
                    element->count > DepthArrayElement::maxCount);
    if (invalidElement) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth array element"
        );
    }
    if (id.value >= depthTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Undeclared frame depth texture: {}", id.value
        );
    }
    if (depthTextures[id.value].shape != expectedShape) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth read shape mismatch: {}", id.value
        );
    }
    return {};
}

FrameAttachmentValidator::FrameAttachmentValidator(
    std::span<const ColorTextureDescription> colorTextures,
    std::span<const DepthTextureDescription> depthTextures
)
    : m_colorTextures(colorTextures),
      m_depthTextures(depthTextures),
      m_writes(depthTextures, colorTextures.size()) {}

Result<void> FrameAttachmentValidator::validateColor(
    const FramePassDescription& pass
) {
    const auto output = std::ranges::find_if(
        pass.colorAttachments, [](const ColorAttachmentPlan& color) {
            return std::holds_alternative<FrameColorId>(color.target);
        }
    );
    const auto* outputId = output == pass.colorAttachments.end()
                               ? nullptr
                               : std::get_if<FrameColorId>(&output->target);
    for (const auto& read : pass.frameColorReads) {
        if (read.id.value >= m_colorTextures.size() ||
            read.parameterName.empty()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid frame color read"
            );
        }
        if (outputId && *outputId == read.id) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Render pass samples its own frame color attachment"
            );
        }
        if (m_writes.color(read.id) != WriteStatus::stored) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame color read requires an earlier storing pass"
            );
        }
    }

    if (not outputId) {
        return {};
    }
    const auto index = outputId->value;
    const bool availableOutput =
        index < m_colorTextures.size() &&
        m_writes.color(*outputId) == WriteStatus::unwritten &&
        pass.colorAttachments.size() == 1;
    const bool validStoreOp = output->storeOp == StoreOp::store ||
                              output->storeOp == StoreOp::discard;
    const bool validClear =
        output->loadOp == LoadOp::clear && isFinite(output->clearColor);
    if (not availableOutput || not validStoreOp || not validClear) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid frame color output"
        );
    }

    const auto& color = m_colorTextures[index];
    if (const auto r = color.validate(); not r) {
        return r;
    }
    const auto r = validateFrameColorDepth(pass, color, m_depthTextures);
    if (not r) {
        return r;
    }

    m_writes.color(*outputId) = output->storeOp == StoreOp::store
                                    ? WriteStatus::stored
                                    : WriteStatus::attempted;
    return {};
}

Result<Opt<DepthFormat>> FrameAttachmentValidator::validateDepth(
    const FramePassDescription& pass
) {
    Opt<DepthFormat> format;
    Opt<FrameDepthSubresource> output;
    if (const auto& depth = pass.depthAttachment) {
        const auto checked = depth->checkedFormat(m_depthTextures);
        if (not checked) {
            return Error::unexpected(checked.error());
        }
        format = *checked;
        output = depth->frameSubresource();
    }

    for (const auto& read : pass.frameDepthReads) {
        if (const auto r = read.validate(m_depthTextures); not r) {
            return Error::unexpected(r.error());
        }
        if (output && output->id == read.id) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Render pass samples its own depth attachment"
            );
        }
        if (not m_writes.depthStored(read.id)) {
            if (read.expectedShape == TextureShape::cube) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Frame depth cube requires six declared storing faces: {}",
                    read.id.value
                );
            }
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame depth read requires an earlier storing pass: {}",
                read.id.value
            );
        }
    }

    if (output) {
        auto& write = m_writes.depth(*output);
        if (write != WriteStatus::unwritten) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Conflicting frame depth output: {}", output->id.value
            );
        }
        write = pass.depthAttachment->storeOp == StoreOp::store
                    ? WriteStatus::stored
                    : WriteStatus::attempted;
    }
    return format;
}

}  // namespace sl
