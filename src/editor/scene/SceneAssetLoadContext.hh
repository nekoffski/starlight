#pragma once

#include "starlight/asset/AssetGuid.hh"

namespace sl {
class AssetSystem;
}

namespace sl::editor {

struct SceneAssetLoadContext {
    AssetSystem& assets;
    AssetLookup lookup;
    Str modelShaderPath;
    Str skyShaderPath{"shaders/sky/skybox.metallib"};
};

}  // namespace sl::editor
