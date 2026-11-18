#include "RenderRequestBuilder.hh"

namespace sl {

Result<RenderRequest> RenderRequestBuilder::build() const {
    auto request = m_request;
    for (const auto& draw : m_draws) {
        if (not draw.material) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Material draw requires a material"
            );
        }
        const auto& material = *draw.material;
        const auto r = material.validateResources();
        if (not r) {
            return Error::unexpected(r.error());
        }
        const auto shader = material.shader().handle();
        if (not shader) {
            return Error::unexpected(shader.error());
        }
        auto blocks = combineShaderParameterBlocks(
            material.parameters().blocks, draw.parameters.blocks
        );
        request.resources.mergeWith(material.parameters().resources);
        request.resources.mergeWith(draw.parameters.resources);
        request.scene.items.push_back({
            .primitives = draw.primitives,
            .shader = *shader,
            .parameters = std::move(blocks),
        });
    }
    return request;
}

}  // namespace sl
