#pragma once

#include <array>
#include <memory>

#include "starlight/asset/Shader.hh"
#include "starlight/renderer/frame/RenderPath.hh"

namespace sl {

class AssetSystem;

namespace editor {

class SceneSession;

struct StarterPresentation {
    // The render path holds handles to these shaders.
    std::array<ShaderRef, 3> shaders;
    std::shared_ptr<const RenderPath> path;
};

Result<StarterPresentation> loadStarterScene(
    AssetSystem& assets, SceneSession& session
);

}  // namespace editor
}  // namespace sl
