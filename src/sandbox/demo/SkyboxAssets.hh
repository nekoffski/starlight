#pragma once

#include "starlight/scene/Scene.hh"

namespace sl {

class AssetSystem;

namespace sandbox {

Skybox loadSkybox(AssetSystem& assets, const GeometryRef& triangle);

}  // namespace sandbox
}  // namespace sl
