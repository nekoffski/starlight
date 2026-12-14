#include "StarterScene.hh"

#include <array>
#include <utility>

#include "SceneSession.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/asset/MaterialBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace sl::editor {
namespace {

Result<ModelRef> makePlatform(
    const ShaderRef& shader, const GeometryRef& cube, const TextureRef& white,
    const SamplerRef& sampler
) {
    struct Piece {
        const char* name;
        Vec3f center;
        Vec3f size;
        Vec4f color;
        MetallicRoughnessParameters surface;
        bool castsShadows{true};
    };
    constexpr std::array pieces{
        Piece{
            "Ground",
            {0.0f, -0.53f, 0.0f},
            {180.0f, 0.26f, 180.0f},
            {0.15f, 0.12f, 0.095f, 1.0f},
            {.perceptualRoughness = 0.98f},
            false
        },
        Piece{
            "Foundation",
            {0.0f, -0.23f, -0.1f},
            {5.4f, 0.34f, 3.9f},
            {0.16f, 0.19f, 0.21f, 1.0f},
            {.perceptualRoughness = 0.9f}
        },
        Piece{
            "Deck",
            {0.0f, -0.06f, -0.1f},
            {5.1f, 0.12f, 3.62f},
            {0.27f, 0.29f, 0.30f, 1.0f},
            {.perceptualRoughness = 0.76f}
        },
        Piece{
            "Deck trim",
            {0.0f, -0.15f, 1.865f},
            {5.15f, 0.05f, 0.045f},
            {0.51f, 0.22f, 0.065f, 1.0f},
            {.perceptualRoughness = 0.44f, .metallic = 0.3f}
        },
        Piece{
            "Step",
            {1.38f, -0.28f, 2.016f},
            {1.58f, 0.24f, 0.55f},
            {0.22f, 0.23f, 0.25f, 1.0f},
            {.perceptualRoughness = 0.8f}
        },
        Piece{
            "Beacon base",
            {1.55f, 0.09f, -0.93f},
            {0.73f, 0.18f, 0.66f},
            {0.12f, 0.15f, 0.17f, 1.0f},
            {.perceptualRoughness = 0.8f}
        },
        Piece{
            "Beacon housing",
            {1.55f, 0.36f, -0.93f},
            {0.51f, 0.48f, 0.49f},
            {0.085f, 0.105f, 0.12f, 1.0f},
            {.perceptualRoughness = 0.58f, .metallic = 0.25f}
        },
        Piece{
            "Beacon lens",
            {1.55f, 0.61f, -0.93f},
            {0.45f, 0.11f, 0.43f},
            {0.8f, 0.34f, 0.08f, 1.0f},
            {.perceptualRoughness = 0.47f,
             .emissiveRadiance = {1.95f, 0.61f, 0.145f}}
        },
        Piece{
            "Beacon cap",
            {1.55f, 0.705f, -0.93f},
            {0.55f, 0.08f, 0.52f},
            {0.15f, 0.17f, 0.19f, 1.0f},
            {.perceptualRoughness = 0.59f, .metallic = 0.2f}
        },
    };
    std::vector<ModelNode> nodes{{.name = "Trail Platform"}};
    nodes.reserve(pieces.size() + 1);
    for (const auto& piece : pieces) {
        const auto material =
            MaterialBuilder{}
                .withShader(shader)
                .withBaseColorTexture(white, sampler)
                .withBaseColor(piece.color)
                .withShadowCasting(piece.castsShadows)
                .addParameter(
                    Str{MetallicRoughnessParameters::blockName}, piece.surface
                )
                .build();
        if (not material) {
            return Error::unexpected(material.error());
        }
        auto mesh = Mesh::create({{.geometry = cube, .material = *material}});
        if (not mesh) {
            return Error::unexpected(mesh.error());
        }
        nodes.push_back({
            .name = piece.name,
            .parent = 0,
            .localToParent = glm::scale(
                glm::translate(Mat4f{1.0f}, piece.center), piece.size
            ),
            .mesh = std::move(*mesh),
        });
    }
    return Model::create(std::move(nodes));
}

}  // namespace

Result<StarterPresentation> loadStarterScene(
    AssetSystem& assets, SceneSession& session
) {
    const auto shader =
        assets.loadShader("shaders/metallic_roughness.metallib");
    if (not shader) {
        return Error::unexpected(shader.error());
    }
    if (const auto ready = assets.waitForPending(); not ready) {
        return Error::unexpected(ready.error());
    }
    auto marker =
        assets.loadModel("models/trail_marker/trail_marker.glb", *shader);
    if (not marker) {
        return Error::unexpected(marker.error());
    }
    // Keep the editable marker available if the optional scenery cannot load.
    if (const auto seeded = session.seedStarterScene(std::move(*marker));
        not seeded) {
        return Error::unexpected(seeded.error());
    }

    auto environment =
        assets.loadEnvironmentMap("skyboxes/industrial_sunset_puresky_1k.hdr");
    if (not environment) {
        return Error::unexpected(environment.error());
    }
    auto skyShader = assets.loadShader("shaders/sky/skybox.metallib");
    if (not skyShader) {
        return Error::unexpected(skyShader.error());
    }
    auto toneShader =
        assets.loadShader("shaders/postprocess/tone_mapping.metallib");
    if (not toneShader) {
        return Error::unexpected(toneShader.error());
    }
    auto depthShader = assets.loadShader("shaders/shadow_caster.metallib");
    if (not depthShader) {
        return Error::unexpected(depthShader.error());
    }
    auto shadowShader =
        assets.loadShader("shaders/metallic_roughness_shadowed.metallib");
    if (not shadowShader) {
        return Error::unexpected(shadowShader.error());
    }
    auto triangle =
        assets.createGeometry(ProceduralGeometry::fullscreenTriangle());
    if (not triangle) {
        return Error::unexpected(triangle.error());
    }
    const auto cube = assets.createGeometry(ProceduralGeometry::cube());
    if (not cube) {
        return Error::unexpected(cube.error());
    }
    const auto white = assets.createTexture({
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba8unormSrgb,
        .pixels = {255, 255, 255, 255},
    });
    if (not white) {
        return Error::unexpected(white.error());
    }
    auto sampler = assets.createSampler({
        .filter = TextureFilter::linear,
        .addressMode = TextureAddressMode::clampToEdge,
    });
    if (not sampler) {
        return Error::unexpected(sampler.error());
    }
    if (const auto ready = assets.waitForPending(); not ready) {
        return Error::unexpected(ready.error());
    }

    const auto toneHandle = toneShader->handle();
    if (not toneHandle) {
        return Error::unexpected(toneHandle.error());
    }
    const auto triangleHandle = triangle->handle();
    if (not triangleHandle) {
        return Error::unexpected(triangleHandle.error());
    }
    const auto baseHandle = shader->handle();
    if (not baseHandle) {
        return Error::unexpected(baseHandle.error());
    }
    const auto depthHandle = depthShader->handle();
    if (not depthHandle) {
        return Error::unexpected(depthHandle.error());
    }
    const auto shadowHandle = shadowShader->handle();
    if (not shadowHandle) {
        return Error::unexpected(shadowHandle.error());
    }
    ForwardRenderPathBuilder path;
    path.useToneMapping({
                            .shader = *toneHandle,
                            .fullscreenTriangle = *triangleHandle,
                            .exposure = 0.85f,
                        })
        .enableShadows({
            .rigidDepth = *depthHandle,
            .shaders =
                {{*baseHandle,
                  {.supportsRigidDepth = true, .receiver = *shadowHandle}}},
            .coverage = {.shadowDistance = 11.0f, .casterReach = 5.0f},
            .resolution = 2048,
        });
    auto builtPath = path.build();
    if (not builtPath) {
        return Error::unexpected(builtPath.error());
    }

    auto platform = makePlatform(*shader, *cube, *white, *sampler);
    if (not platform) {
        return Error::unexpected(platform.error());
    }
    const Skybox skybox{
        .texture = std::move(environment->radiance),
        .sampler = std::move(*sampler),
        .shader = std::move(*skyShader),
        .fullscreenTriangle = std::move(*triangle),
    };
    if (const auto added = session.addStarterEnvironment(
            std::move(*platform), skybox, environment->diffuseIrradiance
        );
        not added) {
        return Error::unexpected(added.error());
    }

    return StarterPresentation{
        .shaders =
            {std::move(*toneShader), std::move(*depthShader),
             std::move(*shadowShader)},
        .path =
            std::make_shared<const ForwardRenderPath>(std::move(*builtPath)),
    };
}

}  // namespace sl::editor
