#include "EditorRenderResources.hh"

#include <utility>

#include "EditorTheme.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "viewport/GizmoRenderPath.hh"

namespace sl::editor {

EditorRenderResources::EditorRenderResources(
    Shaders shaders, GeometryRef fullscreenTriangle, SamplerRef pointSampler,
    f32 pointShadowNearPlane
)
    : m_shaders(std::move(shaders)),
      m_fullscreenTriangle(std::move(fullscreenTriangle)),
      m_pointSampler(std::move(pointSampler)),
      m_pointShadowNearPlane(pointShadowNearPlane) {}

Result<EditorRenderResources> EditorRenderResources::create(
    AssetSystem& assets, const Str& modelShaderPath, f32 pointShadowNearPlane
) {
    auto modelShader = assets.loadShader(modelShaderPath);
    if (not modelShader) {
        return Error::unexpected(modelShader.error());
    }
    auto toneMappingShader =
        assets.loadShader("shaders/postprocess/tone_mapping.metallib");
    if (not toneMappingShader) {
        return Error::unexpected(toneMappingShader.error());
    }
    auto rigidDepthShader = assets.loadShader("shaders/shadow_caster.metallib");
    if (not rigidDepthShader) {
        return Error::unexpected(rigidDepthShader.error());
    }
    auto shadowReceiverShader =
        assets.loadShader("shaders/metallic_roughness_shadowed.metallib");
    if (not shadowReceiverShader) {
        return Error::unexpected(shadowReceiverShader.error());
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

    EditorRenderResources resources{
        {.model = std::move(*modelShader),
         .toneMapping = std::move(*toneMappingShader),
         .rigidDepth = std::move(*rigidDepthShader),
         .shadowReceiver = std::move(*shadowReceiverShader)},
        std::move(*triangle),
        std::move(*sampler),
        pointShadowNearPlane
    };
    if (const auto applied = resources.apply({}); not applied) {
        return Error::unexpected(applied.error());
    }

    resources.loadBloomShaders(assets);
    resources.loadBoundingBoxResources(assets);

    auto gizmo = assets.loadShader("shaders/transform_gizmo.metallib");
    if (gizmo && assets.waitForPending() && gizmo->handle()) {
        resources.m_gizmoShader = std::move(*gizmo);
    } else {
        log::error("Transform gizmo shader unavailable");
    }

    return resources;
}

void EditorRenderResources::loadBloomShaders(AssetSystem& assets) {
    auto extract =
        assets.loadShader("shaders/postprocess/bloom_extract.metallib");
    auto blur = assets.loadShader("shaders/postprocess/bloom_blur.metallib");
    const auto ready = assets.waitForPending();

    if (not extract) {
        m_bloomDiagnostic = extract.error().message();
    } else if (not blur) {
        m_bloomDiagnostic = blur.error().message();
    } else if (not ready) {
        m_bloomDiagnostic = ready.error().message();
    } else if (const auto handle = extract->handle(); not handle) {
        m_bloomDiagnostic = handle.error().message();
    } else if (const auto handle = blur->handle(); not handle) {
        m_bloomDiagnostic = handle.error().message();
    } else {
        m_bloomShaders = BloomShaders{
            .extract = std::move(*extract), .blur = std::move(*blur)
        };
    }
}

std::shared_ptr<const RenderPath> EditorRenderResources::gizmoPath(
    GizmoLayout layout
) const {
    if (not hasGizmo() || layout.triangles.empty()) {
        return path();
    }
    return std::make_shared<const GizmoRenderPath>(
        path(), *m_fullscreenTriangle.handle(), *m_gizmoShader->handle(),
        std::move(layout)
    );
}

void EditorRenderResources::loadBoundingBoxResources(AssetSystem& assets) {
    auto shader = assets.loadShader("shaders/bounding_box.metallib");
    if (not shader) {
        m_boundingBoxDiagnostic = shader.error().message();
        return;
    }

    auto cube = assets.createGeometry(ProceduralGeometry::wireCube());
    const auto ready = assets.waitForPending();
    if (not cube) {
        m_boundingBoxDiagnostic = cube.error().message();
    } else if (not ready) {
        m_boundingBoxDiagnostic = ready.error().message();
    } else if (const auto handle = shader->handle(); not handle) {
        m_boundingBoxDiagnostic = handle.error().message();
    } else if (const auto handle = cube->handle(); not handle) {
        m_boundingBoxDiagnostic = handle.error().message();
    } else {
        m_boundingBoxResources =
            BoundingBoxResources{std::move(*shader), std::move(*cube)};
    }
}

Opt<BoundingBoxDrawOptions> EditorRenderResources::boundingBoxOptions(
    Opt<EntityView> selection
) const {
    if (not m_settings.boundingBoxesEnabled || not m_boundingBoxResources) {
        return {};
    }

    const auto shader = m_boundingBoxResources->shader.handle();
    const auto cube = m_boundingBoxResources->cube.handle();
    log::expect(shader && cube, "Bounding box resources must remain ready");
    return BoundingBoxDrawOptions{
        .primitive = *cube,
        .shader = *shader,
        .selected = selection,
        .color = boundingBoxColor,
        .selectedColor = selectedBoundingBoxColor
    };
}

Result<void> EditorRenderResources::apply(const RenderSettings& settings) {
    if (m_path && settings == m_settings) {
        return {};
    }
    if (const auto valid = settings.validate(); not valid) {
        return valid;
    }

    if (settings.boundingBoxesEnabled && not m_boundingBoxResources) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Bounding box resources unavailable: {}", m_boundingBoxDiagnostic
        );
    }

    auto path = buildPath(settings);
    if (not path) {
        return Error::unexpected(path.error());
    }
    // Publish the settings and their immutable path only after construction
    // succeeds.
    m_settings = settings;
    m_path = std::move(*path);
    return {};
}

Result<ForwardShadowSettings> EditorRenderResources::makeShadowSettings(
    const RenderSettings& settings
) const {
    const auto modelHandle = m_shaders.model.handle();
    if (not modelHandle) {
        return Error::unexpected(modelHandle.error());
    }
    const auto rigidDepthHandle = m_shaders.rigidDepth.handle();
    if (not rigidDepthHandle) {
        return Error::unexpected(rigidDepthHandle.error());
    }
    const auto receiverHandle = m_shaders.shadowReceiver.handle();
    if (not receiverHandle) {
        return Error::unexpected(receiverHandle.error());
    }
    const auto samplerHandle = m_pointSampler.handle();
    if (not samplerHandle) {
        return Error::unexpected(samplerHandle.error());
    }

    ForwardShadowSettings shadows{
        .rigidDepth = *rigidDepthHandle,
        .shaders =
            {{*modelHandle,
              {.supportsRigidDepth = true, .receiver = *receiverHandle}}},
        .coverage =
            {.shadowDistance = settings.shadowDistance,
             .casterReach = settings.casterReach},
        .resolution = settings.directionalResolution,
    };
    if (settings.pointShadowsEnabled) {
        shadows.point = ForwardPointShadowSettings{
            .sampler = *samplerHandle,
            .resolution = settings.pointResolution,
            .nearPlane = m_pointShadowNearPlane,
            .receiverBias = settings.pointReceiverBias,
        };
    }
    return shadows;
}

Result<std::shared_ptr<const RenderPath>> EditorRenderResources::buildPath(
    const RenderSettings& settings
) const {
    ForwardRenderPathBuilder path;
    if (settings.hdrEnabled) {
        const auto toneHandle = m_shaders.toneMapping.handle();
        if (not toneHandle) {
            return Error::unexpected(toneHandle.error());
        }
        const auto triangleHandle = m_fullscreenTriangle.handle();
        if (not triangleHandle) {
            return Error::unexpected(triangleHandle.error());
        }

        path.useToneMapping({
            .shader = *toneHandle,
            .fullscreenTriangle = *triangleHandle,
            .exposure = settings.exposure,
        });

        if (settings.bloomEnabled && m_bloomShaders) {
            const auto extract = m_bloomShaders->extract.handle();
            const auto blur = m_bloomShaders->blur.handle();
            if (not extract) {
                return Error::unexpected(extract.error());
            }
            if (not blur) {
                return Error::unexpected(blur.error());
            }

            path.enableBloom(
                {.filters = {.extract = *extract, .blur = *blur},
                 .strength = settings.bloomStrength}
            );
        }
    } else {
        path.useSurfaceOutput();
    }

    if (settings.shadowsEnabled) {
        const auto shadows = makeShadowSettings(settings);
        if (not shadows) {
            return Error::unexpected(shadows.error());
        }
        path.enableShadows(*shadows);
    }

    auto builtPath = path.build();
    if (not builtPath) {
        return Error::unexpected(builtPath.error());
    }
    return std::make_shared<const ForwardRenderPath>(std::move(*builtPath));
}

}  // namespace sl::editor
