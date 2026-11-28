#include "MetalFrameDepthTextures.hh"

#include <algorithm>
#include <span>

#include "MetalResourcePool.hh"

namespace sl {

MetalFrameDepthTextures::MetalFrameDepthTextures(MetalResourcePool& resources)
    : m_resources(resources) {}

MetalFrameDepthTextures::~MetalFrameDepthTextures() { clear(); }

Result<TextureHandle> MetalFrameDepthTextures::acquire(
    const DepthTextureDescription& description
) {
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
    const auto texture = m_resources.createDepthTexture(description);
    if (not texture) {
        return Error::unexpected(texture.error());
    }

    m_textures.push_back({.description = description, .handle = *texture});
    std::swap(m_textures[m_acquiredCount++], m_textures.back());
    return *texture;
}

void MetalFrameDepthTextures::finishRecording() {
    while (m_textures.size() > m_acquiredCount) {
        m_resources.destroyTexture(m_textures.back().handle);
        m_textures.pop_back();
    }
    m_acquiredCount = 0;
}

void MetalFrameDepthTextures::clear() {
    m_acquiredCount = 0;
    finishRecording();
}

}  // namespace sl
