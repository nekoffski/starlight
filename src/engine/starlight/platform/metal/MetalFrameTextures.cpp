#include "MetalFrameTextures.hh"

#include <algorithm>
#include <kcore/Functional.hh>
#include <span>

#include "MetalResourcePool.hh"

namespace sl {

MetalFrameTextures::MetalFrameTextures(MetalResourcePool& resources)
    : m_resources(resources) {}

MetalFrameTextures::~MetalFrameTextures() { clear(); }

Result<TextureHandle> MetalFrameTextures::acquire(
    const Description& description
) {
    const auto validation = std::visit(
        [](const auto& texture) { return texture.validate(); }, description
    );
    if (not validation) {
        return Error::unexpected(validation.error());
    }

    const auto available = std::span(m_textures).subspan(m_acquiredCount);
    const auto match =
        std::ranges::find(available, description, &Allocation::description);
    if (match != available.end()) {
        auto& acquired = m_textures[m_acquiredCount++];
        std::swap(acquired, *match);
        return acquired.handle;
    }

    if (not available.empty()) {
        m_resources.destroyTexture(m_textures.back().handle);
        m_textures.pop_back();
    }
    m_textures.reserve(m_textures.size() + 1);
    const auto texture = std::visit(
        kc::Overloader{
            [this](const DepthTextureDescription& depth) {
                return m_resources.createDepthTexture(depth);
            },
            [this](const ColorTextureDescription& color) {
                return m_resources.createColorTexture(color);
            },
        },
        description
    );
    if (not texture) {
        return Error::unexpected(texture.error());
    }

    m_textures.push_back({.description = description, .handle = *texture});
    std::swap(m_textures[m_acquiredCount++], m_textures.back());
    return *texture;
}

void MetalFrameTextures::finishRecording() {
    while (m_textures.size() > m_acquiredCount) {
        m_resources.destroyTexture(m_textures.back().handle);
        m_textures.pop_back();
    }
    m_acquiredCount = 0;
}

void MetalFrameTextures::clear() {
    m_acquiredCount = 0;
    finishRecording();
}

}  // namespace sl
