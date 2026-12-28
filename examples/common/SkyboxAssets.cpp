#include "SkyboxAssets.hh"

#include "starlight/asset/AssetSystem.hh"

namespace sl::sandbox {

Result<Skybox> SkyboxAssets::makeSkybox(
    AssetSystem& assets, const TextureRef& radiance, const GeometryRef& triangle
) {
    auto sampler = assets.createSampler({
        .filter = TextureFilter::linear,
        .addressMode = TextureAddressMode::clampToEdge,
    });
    if (not sampler) {
        return Error::unexpected(sampler.error());
    }
    auto shader = assets.loadShader("shaders/sky/skybox.metallib");
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    if (auto ready = assets.waitForPending(); not ready) {
        return Error::unexpected(ready.error());
    }
    return Skybox{
        .texture = radiance,
        .sampler = *sampler,
        .shader = *shader,
        .fullscreenTriangle = triangle,
    };
}

}  // namespace sl::sandbox
