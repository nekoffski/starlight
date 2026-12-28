#pragma once

#include <kcore/Concepts.hh>
#include <string_view>

#include "starlight/scene/SceneResources.hh"

namespace sl {

class AssetSystem;

namespace sandbox {

constexpr std::string_view sandboxPanoramaPath =
    "skyboxes/industrial_sunset_puresky_1k.hdr";

class SkyboxAssets : public kc::StaticClass {
   public:
    static Result<Skybox> makeSkybox(
        AssetSystem& assets, const TextureRef& radiance,
        const GeometryRef& triangle
    );
};

}  // namespace sandbox
}  // namespace sl
