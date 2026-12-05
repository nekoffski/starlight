#include "SkyboxAssets.hh"

#include <kcore/Unwrap.hh>

#include "starlight/asset/AssetSystem.hh"

namespace sl::sandbox {

Skybox loadSkybox(AssetSystem& assets, const GeometryRef& triangle) {
    Skybox skybox{
        .texture = kc::unwrap(
            assets.loadTexture("skyboxes/industrial_sunset_puresky_1k.hdr")
        ),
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

}  // namespace sl::sandbox
