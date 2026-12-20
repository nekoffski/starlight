#include "EditorRenderResources.hh"

#include <utility>

#include "starlight/asset/AssetSystem.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"

namespace sl::editor {

EditorRenderResources::EditorRenderResources(
    std::array<ShaderRef, 4> shaders, GeometryRef fullscreenTriangle,
    SamplerRef pointSampler, std::shared_ptr<const RenderPath> path
)
    : m_shaders(std::move(shaders)),
      m_fullscreenTriangle(std::move(fullscreenTriangle)),
      m_pointSampler(std::move(pointSampler)),
      m_path(std::move(path)) {}

Result<EditorRenderResources> EditorRenderResources::create(
    AssetSystem& assets, const Str& modelShaderPath, f32 pointShadowNearPlane
) {
    auto shader = assets.loadShader(modelShaderPath);
    if (not shader) {
        return Error::unexpected(shader.error());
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

    auto sampler = assets.createSampler(
        {.filter = TextureFilter::nearest,
         .addressMode = TextureAddressMode::clampToEdge}
    );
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

    const auto samplerHandle = sampler->handle();
    if (not samplerHandle) {
        return Error::unexpected(samplerHandle.error());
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
            .point = ForwardPointShadowSettings{
                .sampler = *samplerHandle, .nearPlane = pointShadowNearPlane
            },
        });
    auto builtPath = path.build();
    if (not builtPath) {
        return Error::unexpected(builtPath.error());
    }

    return EditorRenderResources{
        {std::move(*shader), std::move(*toneShader), std::move(*depthShader),
         std::move(*shadowShader)},
        std::move(*triangle),
        std::move(*sampler),
        std::make_shared<const ForwardRenderPath>(std::move(*builtPath)),
    };
}

}  // namespace sl::editor
