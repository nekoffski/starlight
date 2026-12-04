#include "RenderGraph.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_set>

namespace sl {
namespace {

constexpr u32 cubeFaceCount = u32(CubeFace::negativeZ) + 1;

enum class FaceWrite : u8 { unwritten, attempted, stored };

struct FrameDepthState {
    Opt<TextureHandle> handle;
    std::array<FaceWrite, cubeFaceCount> faces{};
};

struct FrameDepthRecording {
    explicit FrameDepthRecording(
        std::span<const DepthTextureDescription> descriptions
    )
        : descriptions(descriptions), textures(descriptions.size()) {}

    std::span<const DepthTextureDescription> descriptions;
    std::vector<FrameDepthState> textures;
};

Error feedbackError() {
    return Error{
        kc::ErrorCode::invalidArgument,
        "Render pass samples its own depth attachment"
    };
}

Result<void> validateDepthRead(
    TextureHandle texture, const std::unordered_set<TextureHandle>& storedDepth,
    Opt<TextureHandle> depthTarget
) {
    if (depthTarget == texture) {
        return Error::unexpected(feedbackError());
    }
    if (not storedDepth.contains(texture)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Sampled depth requires an earlier pass that stored it"
        );
    }
    return {};
}

Result<DepthAttachment> resolveFrameDepthWrite(
    const FrameDepthOutput& output, FrameDepthRecording& frameDepth,
    RenderPassRecorder& recorder
) {
    if (const auto r = output.validate(frameDepth.descriptions); not r) {
        return Error::unexpected(r.error());
    }

    auto& state = frameDepth.textures[output.id.value];
    const auto* face = std::get_if<CubeFace>(&output.target);
    const bool attempted = face
                               ? state.faces[u32(*face)] != FaceWrite::unwritten
                               : state.handle.has_value();
    if (attempted) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Conflicting frame depth output: {}", output.id.value
        );
    }

    const auto& description = frameDepth.descriptions[output.id.value];
    if (not state.handle) {
        const auto texture = recorder.acquireSampledDepthTexture(description);
        if (not texture) {
            return Error::unexpected(texture.error());
        }
        state.handle = *texture;
    }

    DepthAttachment attachment{
        .target = DepthTexture2D{*state.handle},
        .format = description.format,
        .clearDepth = output.clearDepth,
        .storeOp = output.storeOp,
    };
    if (face) {
        attachment.target = DepthCubeFace{*state.handle, *face};
        state.faces[u32(*face)] = FaceWrite::attempted;
    }
    return attachment;
}

Result<std::vector<FrameTextureBinding>> resolveFrameDepthReads(
    std::span<const FrameDepthRead> reads,
    const FrameDepthRecording& frameDepth,
    const std::unordered_set<TextureHandle>& storedDepth,
    Opt<TextureHandle> depthTarget
) {
    std::vector<FrameTextureBinding> bindings;
    bindings.reserve(reads.size());
    for (const auto& read : reads) {
        if (const auto r = read.validate(frameDepth.descriptions); not r) {
            return Error::unexpected(r.error());
        }
        const auto index = read.id.value;
        const auto& state = frameDepth.textures[index];
        if (not state.handle) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Missing frame depth output: {}", read.id.value
            );
        }
        const auto texture = *state.handle;
        if (read.expectedShape == TextureShape::cube) {
            if (depthTarget == texture) {
                return Error::unexpected(feedbackError());
            }
            const bool complete =
                std::ranges::all_of(state.faces, [](FaceWrite face) {
                    return face == FaceWrite::stored;
                });
            if (not complete) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Frame depth cube requires six stored faces: {}",
                    read.id.value
                );
            }
        } else {
            const auto r = validateDepthRead(texture, storedDepth, depthTarget);
            if (not r) {
                return Error::unexpected(r.error());
            }
        }
        bindings.push_back({
            .texture = texture,
            .parameter = read.parameterBlock(
                {.textureIndex = texture.id, .available = 1}
            ),
        });
    }
    return bindings;
}

bool aliasesFrameDepthCube(
    const Opt<DepthAttachment>& attachment,
    const FrameDepthRecording& frameDepth
) {
    if (not attachment) {
        return false;
    }
    if (const auto* cube = std::get_if<DepthCubeFace>(&attachment->target)) {
        return std::ranges::any_of(frameDepth.textures, [&](const auto& state) {
            return state.handle == cube->texture;
        });
    }
    return false;
}

Result<void> validateFrameColorDepth(
    const RenderGraphPassDescription& pass,
    const ColorTextureDescription& color,
    std::span<const DepthTextureDescription> depthTextures
) {
    const bool usesSurfaceDepth =
        pass.depthAttachment &&
        std::holds_alternative<SurfaceDepth>(pass.depthAttachment->target);
    if (usesSurfaceDepth) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame color output cannot use surface depth"
        );
    }

    const auto& output = pass.frameDepthOutput;
    if (not output) {
        return {};
    }
    if (const auto r = output->validate(depthTextures); not r) {
        return r;
    }
    const auto& depth = depthTextures[output->id.value];
    const bool matchingExtent =
        depth.width == color.width && depth.height == color.height;
    if (not matchingExtent) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth and color target sizes must match"
        );
    }
    return {};
}

}  // namespace

Result<void> FrameDepthOutput::validate(
    std::span<const DepthTextureDescription> depthTextures
) const {
    if (id.value >= depthTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Undeclared frame depth texture: {}", id.value
        );
    }
    if (not std::isfinite(clearDepth) || clearDepth < 0.0f ||
        clearDepth > 1.0f) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid depth clear value"
        );
    }
    const auto& texture = depthTextures[id.value];
    const auto* face = std::get_if<CubeFace>(&target);
    const auto targetShape =
        face ? TextureShape::cube : TextureShape::texture2D;
    if (texture.shape != targetShape) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Frame depth output shape mismatch: {}", id.value
        );
    }
    if (face && u32(*face) >= cubeFaceCount) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid frame depth cube face"
        );
    }
    const bool validStoreOp =
        storeOp == StoreOp::store || (not face && storeOp == StoreOp::discard);
    if (not validStoreOp) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid frame depth store operation"
        );
    }
    return texture.validate();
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

ShaderParameterBlock FrameDepthRead::parameterBlock(
    FrameDepthTextureIndex index
) const {
    return ShaderParameterBlock::fromValue(parameterName, index);
}

ShaderParameterBlock FrameColorRead::parameterBlock(u32 textureIndex) const {
    return ShaderParameterBlock::fromValue(
        parameterName, Vec4u{textureIndex, 0, 0, 0}
    );
}

FrameColorValidation::FrameColorValidation(
    std::span<const ColorTextureDescription> descriptions,
    std::span<const DepthTextureDescription> depthTextures
)
    : m_descriptions(descriptions),
      m_depthTextures(depthTextures),
      m_writes(descriptions.size()) {}

Result<void> FrameColorValidation::validatePass(
    const RenderGraphPassDescription& pass
) {
    const auto& output = pass.frameColorOutput;
    for (const auto& read : pass.frameColorReads) {
        const auto index = read.id.value;
        if (index >= m_descriptions.size() || read.parameterName.empty()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Invalid frame color read"
            );
        }
        if (output && output->id == read.id) {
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

    if (not output) {
        return {};
    }
    const auto index = output->id.value;
    const bool availableOutput = index < m_descriptions.size() &&
                                 not m_writes[index] &&
                                 pass.colorAttachments.empty();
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

void RenderGraph::addRenderPass(
    RenderGraphPassDescription description, RenderGraphPassCallback record
) {
    m_passes.push_back({std::move(description), std::move(record)});
}

Result<void> RenderGraph::record(
    RenderPassRecorder& recorder,
    std::span<const DepthTextureDescription> depthTextures,
    std::span<const ColorTextureDescription> colorTextures
) {
    std::unordered_set<TextureHandle> storedDepth;
    FrameDepthRecording frameDepth{depthTextures};
    FrameColorValidation colorPlan{colorTextures, depthTextures};
    std::vector<Opt<TextureHandle>> storedColors(colorTextures.size());
    for (const auto& pass : m_passes) {
        const auto& graphPass = pass.description;
        if (const auto r = colorPlan.validatePass(graphPass); not r) {
            return r;
        }
        const bool hasSkippedColorProducer = std::ranges::any_of(
            graphPass.frameColorReads, [&](const FrameColorRead& read) {
                return not storedColors[read.id.value].has_value();
            }
        );
        if (hasSkippedColorProducer) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame color producer was skipped"
            );
        }
        RenderPassDescription description{
            .label = graphPass.label,
            .colorAttachments = graphPass.colorAttachments,
            .depthAttachment = graphPass.depthAttachment,
        };
        for (const auto& attachment : description.colorAttachments) {
            const auto* texture =
                std::get_if<TextureHandle>(&attachment.target);
            if (texture && std::ranges::contains(
                               storedColors, Opt<TextureHandle>{*texture}
                           )) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Frame color attachments must use their declared ID"
                );
            }
        }
        ColorAttachment colorAttachment;
        if (const auto& output = graphPass.frameColorOutput) {
            const auto index = output->id.value;
            const auto texture =
                recorder.acquireSampledColorTexture(colorTextures[index]);
            if (not texture) {
                return Error::unexpected(texture.error());
            }
            colorAttachment = {
                .target = *texture,
                .loadOp = output->loadOp,
                .storeOp = output->storeOp,
                .clearColor = output->clearColor,
            };
            description.colorAttachments = std::span{&colorAttachment, 1};
        }
        if (const auto& output = graphPass.frameDepthOutput; output) {
            if (description.depthAttachment) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Conflicting frame depth output: {}", output->id.value
                );
            }
            auto attachment =
                resolveFrameDepthWrite(*output, frameDepth, recorder);
            if (not attachment) {
                return Error::unexpected(attachment.error());
            }
            description.depthAttachment = std::move(*attachment);
        } else if (
            aliasesFrameDepthCube(description.depthAttachment, frameDepth)
        ) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Frame depth cube attachments must use their declared ID"
            );
        }

        const auto& depth = description.depthAttachment;
        const auto depthTarget =
            depth.and_then(&DepthAttachment::textureHandle);
        for (const auto texture : graphPass.sampledDepthOutputs) {
            const auto r = validateDepthRead(texture, storedDepth, depthTarget);
            if (not r) {
                return r;
            }
        }
        auto bindings = resolveFrameDepthReads(
            graphPass.frameDepthReads, frameDepth, storedDepth, depthTarget
        );
        if (not bindings) {
            return Error::unexpected(bindings.error());
        }
        for (const auto& read : graphPass.frameColorReads) {
            const auto texture = *storedColors[read.id.value];
            bindings->push_back({texture, read.parameterBlock(texture.id)});
        }

        // Invalidate older contents so a skipped rewrite cannot satisfy a read.
        if (depthTarget) {
            storedDepth.erase(*depthTarget);
        }

        const auto encodePass = [&](RenderPassEncoder& encoder) {
            return pass.record(encoder, *bindings);
        };
        const auto r = recorder.renderPass(description, encodePass);
        if (not r) {
            const bool skip =
                graphPass.unavailableSurface ==
                    UnavailableSurfacePolicy::skipPass &&
                r.error().code() == ErrorCode::renderSurfaceNotDrawable;
            if (skip) {
                continue;
            }
            return r;
        }

        if (const auto& output = graphPass.frameColorOutput;
            output && output->storeOp == StoreOp::store) {
            storedColors[output->id.value] =
                std::get<TextureHandle>(colorAttachment.target);
        }
        if (depth && depth->storeOp == StoreOp::store) {
            if (const auto* flat =
                    std::get_if<DepthTexture2D>(&depth->target)) {
                storedDepth.insert(flat->texture);
            }
        }
        if (const auto& output = graphPass.frameDepthOutput) {
            if (const auto* face = std::get_if<CubeFace>(&output->target)) {
                frameDepth.textures[output->id.value].faces[u32(*face)] =
                    FaceWrite::stored;
            }
        }
    }
    return {};
}

}  // namespace sl
