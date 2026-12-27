#pragma once

#include <memory>

#include "RenderSettings.hh"
#include "starlight/asset/Geometry.hh"
#include "starlight/asset/Sampler.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/scene/BoundingBoxDrawOptions.hh"

namespace sl {

class AssetSystem;
class RenderPath;

namespace editor {

struct GizmoLayout;

class EditorRenderResources final {
    struct Shaders {
        ShaderRef model;
        ShaderRef toneMapping;
        ShaderRef rigidDepth;
        ShaderRef shadowReceiver;
    };

    struct BloomShaders {
        ShaderRef extract;
        ShaderRef blur;
    };

    struct BoundingBoxResources {
        ShaderRef shader;
        GeometryRef cube;
    };

   public:
    static Result<EditorRenderResources> create(
        AssetSystem& assets, const Str& modelShaderPath,
        f32 pointShadowNearPlane
    );

    EditorRenderResources(EditorRenderResources&&) = default;

    // Keep this engine-thread owner alive while its paths are in use.
    std::shared_ptr<const RenderPath> path() const { return m_path; }
    bool hasGizmo() const { return bool(m_gizmoShader); }
    std::shared_ptr<const RenderPath> gizmoPath(GizmoLayout layout) const;
    const RenderSettings& settings() const { return m_settings; }
    const Str& bloomDiagnostic() const { return m_bloomDiagnostic; }

    Result<void> apply(const RenderSettings& settings);
    Opt<BoundingBoxDrawOptions> boundingBoxOptions(
        Opt<EntityView> selection
    ) const;

   private:
    EditorRenderResources(
        Shaders shaders, GeometryRef fullscreenTriangle,
        SamplerRef pointSampler, f32 pointShadowNearPlane
    );

    void loadBloomShaders(AssetSystem& assets);
    void loadBoundingBoxResources(AssetSystem& assets);

    Result<ForwardShadowSettings> makeShadowSettings(
        const RenderSettings& settings
    ) const;
    Result<std::shared_ptr<const RenderPath>> buildPath(
        const RenderSettings& settings
    ) const;

    Shaders m_shaders;
    GeometryRef m_fullscreenTriangle;
    Opt<ShaderRef> m_gizmoShader;
    SamplerRef m_pointSampler;
    f32 m_pointShadowNearPlane;

    Opt<BloomShaders> m_bloomShaders;
    Str m_bloomDiagnostic;

    Opt<BoundingBoxResources> m_boundingBoxResources;
    Str m_boundingBoxDiagnostic;

    RenderSettings m_settings;
    std::shared_ptr<const RenderPath> m_path;
};

}  // namespace editor
}  // namespace sl
