#pragma once

#include <utility>
#include <variant>
#include <vector>

#include "BoundingBoxDrawOptions.hh"
#include "Scene.hh"
#include "starlight/asset/Material.hh"
#include "starlight/asset/Mesh.hh"
#include "starlight/asset/Model.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/frame/RenderRequest.hh"
#include "starlight/renderer/frame/RenderScene.hh"

namespace sl {

// Primitive selections sharing one material and parameter set. Retains the
// material; primitive handles and extra resource handles are non-owning.
struct PrimitiveBatchDraw {
    MaterialRef material;
    std::vector<PrimitiveDraw> primitives;
    ShaderParameters parameters;
};

// Retains the mesh, including its geometry and materials.
struct MeshDraw {
    MeshRef mesh;
    ShaderParameters parameters;
};

struct ModelDraw {
    ModelRef model;
    Mat4f modelToWorld{1.0f};
    ShaderParameters parameters;
};

class RenderRequestBuilder {
   public:
    // Replace the scene snapshot. Explicit draws follow the scene's models.
    RenderRequestBuilder& setScene(const Scene& scene);

    // Capture world bounds and the selection color before the request is
    // queued.
    Result<void> setBoundingBoxes(
        const Scene& scene, const Opt<BoundingBoxDrawOptions>& options
    );

    RenderRequestBuilder& addView(RenderView view) {
        m_request.views.push_back(std::move(view));
        return *this;
    }

    RenderRequestBuilder& setClearColor(Vec4f color) {
        m_request.clearColor = color;
        return *this;
    }

    RenderRequestBuilder& addDraw(PrimitiveBatchDraw draw) {
        m_draws.push_back(std::move(draw));
        return *this;
    }

    RenderRequestBuilder& addMesh(MeshDraw draw) {
        m_draws.push_back(std::move(draw));
        return *this;
    }

    RenderRequestBuilder& addModel(ModelDraw draw) {
        m_draws.push_back(std::move(draw));
        return *this;
    }

    Result<RenderRequest> build() const;

   private:
    using Draw = std::variant<PrimitiveBatchDraw, MeshDraw, ModelDraw>;

    static std::vector<PrimitiveBatchDraw> resolveDraws(
        const PrimitiveBatchDraw& draw
    );
    static Result<std::vector<PrimitiveBatchDraw>> resolveDraws(
        const MeshDraw& draw
    );
    static Result<std::vector<PrimitiveBatchDraw>> resolveDraws(
        const ModelDraw& draw
    );
    static Result<DrawGroup> prepareDraw(const PrimitiveBatchDraw& draw);

    RenderRequest m_request;
    std::vector<ModelDraw> m_sceneModels;
    std::vector<Draw> m_draws;
    SceneBackground m_background;
    Opt<SpecularEnvironmentAssets> m_specularEnvironment;
};

}  // namespace sl
