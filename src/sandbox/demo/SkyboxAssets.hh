#pragma once

#include <string_view>

#include "starlight/scene/Scene.hh"

namespace sl {

class AssetSystem;

namespace sandbox {

constexpr std::string_view sandboxPanoramaPath =
    "skyboxes/industrial_sunset_puresky_1k.hdr";

Skybox makeSkybox(
    AssetSystem& assets, const TextureRef& radiance, const GeometryRef& triangle
);
Skybox loadSkybox(AssetSystem& assets, const GeometryRef& triangle);

}  // namespace sandbox
}  // namespace sl
