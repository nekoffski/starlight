#pragma once

#include <kcore/Concepts.hh>
#include <vector>

#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

class MetalResourcePool;

class MetalFrameDepthTextures : public kc::NonCopyable, public kc::NonMovable {
   public:
    explicit MetalFrameDepthTextures(MetalResourcePool& resources);
    ~MetalFrameDepthTextures();

    Result<TextureHandle> acquire(const DepthTextureDescription& description);
    void finishRecording();
    void clear();

   private:
    struct Allocation {
        DepthTextureDescription description;
        TextureHandle handle;
    };

    MetalResourcePool& m_resources;
    std::vector<Allocation> m_textures;
    u64 m_acquiredCount{0};
};

}  // namespace sl
