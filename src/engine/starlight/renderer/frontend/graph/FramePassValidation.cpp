#include "FramePassValidation.hh"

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
    const auto id = depth.frameTextureId();
    if (not id) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame color output cannot use surface depth"
        );
    }

    if (const auto r = depth.checkedFormat(depthTextures); not r) {
        return Error::unexpected(r.error());
    }
    const auto& texture = depthTextures[id->value];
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

Opt<FrameDepthId> PassDepth::frameTextureId() const {
    if (const auto* flat = std::get_if<Depth2D>(&target)) {
        return flat->id;
    }
    if (const auto* cube = std::get_if<CubeFaceDepth>(&target)) {
        return cube->id;
    }
    return {};
}

Result<DepthFormat> PassDepth::checkedFormat(
    std::span<const DepthTextureDescription> depthTextures
) const {
    const auto id = frameTextureId();
    if (not id) {
        return DepthFormat::depth32float;
    }
    if (id->value >= depthTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Undeclared frame depth texture: {}", id->value
        );
    }
    if (not std::isfinite(clearDepth) || clearDepth < 0.0f ||
        clearDepth > 1.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth clear value"
        );
    }
    const auto& texture = depthTextures[id->value];
    const auto* cube = std::get_if<CubeFaceDepth>(&target);
    const auto targetShape =
        cube ? TextureShape::cube : TextureShape::texture2D;
    if (texture.shape != targetShape) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth output shape mismatch: {}", id->value
        );
    }
    if (cube && u32(cube->face) >= cubeFaceCount) {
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

FrameColorValidation::FrameColorValidation(
    std::span<const ColorTextureDescription> descriptions,
    std::span<const DepthTextureDescription> depthTextures
)
    : m_descriptions(descriptions),
      m_depthTextures(depthTextures),
      m_writes(descriptions.size()) {}

Result<void> FrameColorValidation::validatePass(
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
        const auto index = read.id.value;
        if (index >= m_descriptions.size() || read.parameterName.empty()) {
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
        if (m_writes[index] != StoreOp::store) {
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
    const bool availableOutput = index < m_descriptions.size() &&
                                 not m_writes[index] &&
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

    const auto& color = m_descriptions[index];
    if (const auto r = color.validate(); not r) {
        return r;
    }
    const auto r = validateFrameColorDepth(pass, color, m_depthTextures);
    if (not r) {
        return r;
    }

    m_writes[index] = output->storeOp;
    return {};
}

}  // namespace sl
