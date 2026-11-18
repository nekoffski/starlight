#include "RenderRequestBuilder.hh"

namespace sl {

RenderRequest RenderRequestBuilder::build() const {
    auto request = m_request;
    for (const auto& draw : m_draws) {
        const auto& material = draw.material.get();
        auto blocks = combineShaderParameterBlocks(
            material.parameters().blocks, draw.parameters.blocks
        );
        request.resources.mergeWith(material.parameters().resources);
        request.resources.mergeWith(draw.parameters.resources);
        request.scene.items.push_back({
            .primitives = draw.primitives,
            .shader = material.shader(),
            .parameters = std::move(blocks),
        });
    }
    return request;
}

}  // namespace sl
