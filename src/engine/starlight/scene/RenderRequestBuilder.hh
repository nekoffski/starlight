#pragma once

#include <utility>
#include <vector>

#include "starlight/asset/Material.hh"
#include "starlight/renderer/frontend/RenderRequest.hh"

namespace sl {

// Retains the material; primitive handles and extra resource handles are
// non-owning.
struct MaterialDraw {
    MaterialRef material;
    std::vector<PrimitiveDraw> primitives;
    ShaderParameters parameters;
};

class RenderRequestBuilder {
   public:
    explicit RenderRequestBuilder(RenderRequest request = {})
        : m_request(std::move(request)) {}

    RenderRequestBuilder& addView(RenderView view) {
        m_request.views.push_back(std::move(view));
        return *this;
    }

    RenderRequestBuilder& setClearColor(Vec4f color) {
        m_request.clearColor = color;
        return *this;
    }

    RenderRequestBuilder& addDraw(MaterialDraw draw) {
        m_draws.push_back(std::move(draw));
        return *this;
    }

    Result<RenderRequest> build() const;

   private:
    RenderRequest m_request;
    std::vector<MaterialDraw> m_draws;
};

}  // namespace sl
