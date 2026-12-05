#include "SkyboxAssets.hh"

#include <kcore/Unwrap.hh>

#include "starlight/asset/AssetSystem.hh"

namespace sl::sandbox {

Skybox loadSkybox(AssetSystem& assets, const GeometryRef& triangle) {
    constexpr u32 faceSize = 256;
    Skybox skybox{
        .texture = kc::unwrap(assets.loadCubeFromHdrPanorama(
            "skyboxes/industrial_sunset_puresky_1k.hdr", faceSize
        )),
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
