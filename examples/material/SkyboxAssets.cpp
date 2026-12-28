#include "SkyboxAssets.hh"

#include <kcore/Unwrap.hh>

#include "starlight/asset/AssetSystem.hh"

namespace sl::sandbox {

Skybox makeSkybox(
    AssetSystem& assets, const TextureRef& radiance, const GeometryRef& triangle
) {
    Skybox skybox{
        .texture = radiance,
        .sampler = kc::unwrap(assets.createSampler({
            .filter = TextureFilter::linear,
            .addressMode = TextureAddressMode::clampToEdge,
        })),
        .shader = kc::unwrap(assets.loadShader("shaders/sky/skybox.metallib")),
        .fullscreenTriangle = triangle,
    };
    kc::unwrap(assets.waitForPending());
    return skybox;
}

Skybox loadSkybox(AssetSystem& assets, const GeometryRef& triangle) {
    const auto radiance = kc::unwrap(assets.loadTexture(sandboxPanoramaPath));
    return makeSkybox(assets, radiance, triangle);
}

}  // namespace sl::sandbox
