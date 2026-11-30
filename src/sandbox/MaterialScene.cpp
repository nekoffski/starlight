#include "MaterialScene.hh"

#include <array>
#include <kcore/Unwrap.hh>
#include <memory>

#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frontend/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace sl::sandbox {

MaterialScene::MaterialScene(AssetSystem& assets, PointShadows pointShadows) {
    const auto shader =
        kc::unwrap(assets.loadShader("shaders/metallic_roughness.metallib"));
    m_shadowedShader = kc::unwrap(
        assets.loadShader("shaders/metallic_roughness_shadowed.metallib")
    );
    m_rigidDepthShader =
        kc::unwrap(assets.loadShader("shaders/shadow_caster.metallib"));
    const auto sphere =
        kc::unwrap(assets.createGeometry(ProceduralGeometry::sphere()));
    const auto cube =
        kc::unwrap(assets.createGeometry(ProceduralGeometry::cube()));
    const auto texture = kc::unwrap(assets.createTexture({
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba8unormSrgb,
        .pixels = {240, 240, 240, 255},
    }));
    const auto sampler = kc::unwrap(assets.createSampler({}));
    if (pointShadows == PointShadows::enabled) {
        m_pointShadowSampler = kc::unwrap(assets.createSampler({
            .filter = TextureFilter::nearest,
            .addressMode = TextureAddressMode::clampToEdge,
        }));
    }
    kc::unwrap(assets.waitForPending());

    ForwardShadowSettings shadows{
        .rigidDepth = kc::unwrap(m_rigidDepthShader.handle()),
        .shaders =
            {{kc::unwrap(shader.handle()),
              {.supportsRigidDepth = true,
               .receiver = kc::unwrap(m_shadowedShader.handle())}}},
        .coverage = {.shadowDistance = 16.0f, .casterReach = 5.0f},
        .resolution = 2048,
    };
    if (pointShadows == PointShadows::enabled) {
        shadows.point = ForwardPointShadowSettings{
            .sampler = kc::unwrap(m_pointShadowSampler.handle()),
        };
    }
    m_drawOptions.path = std::make_shared<const ForwardRenderPath>(shadows);

    const auto makeMaterial = [&](MetallicRoughnessParameters surface,
                                  Vec4f color, bool castsShadows) {
        return kc::unwrap(
            MaterialBuilder{}
                .withShader(shader)
                .withBaseColorTexture(texture, sampler)
                .withBaseColor(color)
                .addParameter(
                    Str{MetallicRoughnessParameters::blockName}, surface
                )
                .withShadowCasting(castsShadows)
                .build()
        );
    };
    struct Sample {
        const char* name;
        f32 x;
        Vec4f color;
        MetallicRoughnessParameters surface;
    };
    const Vec4f dielectricColor{0.30f, 0.36f, 0.46f, 1.0f};
    const std::array samples{
        Sample{"Matte dielectric", -2.25f, dielectricColor, {0.72f, 0.0f}},
        Sample{"Glossy dielectric", 0.0f, dielectricColor, {0.31f, 0.0f}},
        Sample{"Copper", 2.25f, {0.52f, 0.22f, 0.08f, 1.0f}, {0.52f, 1.0f}},
    };
    const Mat4f identity{1.0f};
    for (const auto& sample : samples) {
        const auto material = makeMaterial(sample.surface, sample.color, true);
        const auto model =
            kc::unwrap(Model::fromGeometry(sphere, material, sample.name));
        kc::unwrap(m_scene.addModel(
            model, glm::translate(identity, Vec3f{sample.x, 1.0f, 0.0f})
        ));
    }

    const auto floorMaterial =
        makeMaterial({0.9f}, {0.22f, 0.24f, 0.28f, 1.0f}, false);
    const auto floor =
        kc::unwrap(Model::fromGeometry(cube, floorMaterial, "Floor"));
    const auto floorToWorld =
        glm::translate(identity, Vec3f{0.0f, -0.125f, 0.0f});
    kc::unwrap(m_scene.addModel(
        floor, glm::scale(floorToWorld, Vec3f{15.0f, 0.25f, 12.0f})
    ));

    const auto postMaterial =
        makeMaterial({0.8f}, {0.60f, 0.50f, 0.35f, 1.0f}, true);
    const auto post =
        kc::unwrap(Model::fromGeometry(cube, postMaterial, "Shadow post"));
    // The shadow crosses the glossy highlight from the starting camera pose.
    const auto postToWorld =
        glm::translate(identity, Vec3f{-1.32f, 1.3f, 1.7f});
    kc::unwrap(m_scene.addModel(
        post, glm::scale(postToWorld, Vec3f{0.32f, 2.6f, 0.32f})
    ));

    // m_scene.addDirectionalLight(
    //     {.directionTo = {-0.72f, 0.9f, 0.8f}, .intensity = 1.55f}
    // );
}

}  // namespace sl::sandbox
