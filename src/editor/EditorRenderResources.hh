#pragma once

#include <array>
#include <memory>

#include "starlight/asset/Geometry.hh"
#include "starlight/asset/Sampler.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/frame/RenderPath.hh"

namespace sl {

class AssetSystem;

namespace editor {

class EditorRenderResources final {
   public:
    static Result<EditorRenderResources> create(
        AssetSystem& assets, const Str& modelShaderPath,
        f32 pointShadowNearPlane
    );

    EditorRenderResources(EditorRenderResources&&) = default;

    // Keep this engine-thread owner alive while the path is in use.
    const std::shared_ptr<const RenderPath>& path() const { return m_path; }

   private:
    EditorRenderResources(
        std::array<ShaderRef, 4> shaders, GeometryRef fullscreenTriangle,
        SamplerRef pointSampler, std::shared_ptr<const RenderPath> path
    );

    std::array<ShaderRef, 4> m_shaders;
    GeometryRef m_fullscreenTriangle;
    SamplerRef m_pointSampler;
    std::shared_ptr<const RenderPath> m_path;
};

}  // namespace editor
}  // namespace sl
