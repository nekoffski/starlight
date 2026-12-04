#pragma once

#include <kcore/Concepts.hh>
#include <variant>
#include <vector>

#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

class MetalResourcePool;

class MetalFrameTextures : public kc::NonCopyable, public kc::NonMovable {
   public:
    using Description =
        std::variant<DepthTextureDescription, ColorTextureDescription>;

    explicit MetalFrameTextures(MetalResourcePool& resources);
    ~MetalFrameTextures();

    Result<TextureHandle> acquire(const Description& description);
    void finishRecording();
    void clear();

   private:
    struct Allocation {
        Description description;
        TextureHandle handle;
    };

    MetalResourcePool& m_resources;
    std::vector<Allocation> m_textures;
    u64 m_acquiredCount{0};
};

}  // namespace sl
