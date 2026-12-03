#include "RenderRequestBuilder.hh"

#include <iterator>

#include "starlight/renderer/core/TransformParameters.hh"

namespace sl {
namespace {

std::vector<PrimitiveBatchDraw> resolveDraws(const PrimitiveBatchDraw& draw) {
    return {draw};
}

Result<std::vector<PrimitiveBatchDraw>> resolveDraws(const MeshDraw& draw) {
    if (not draw.mesh) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Mesh draw requires a mesh"
        );
    }
    std::vector<PrimitiveBatchDraw> draws;
    draws.reserve(draw.mesh->parts().size());
    for (const auto& part : draw.mesh->parts()) {
        const auto primitive = part.geometry.handle();
        if (not primitive) {
            return Error::unexpected(primitive.error());
        }
        const PrimitiveDraw primitiveDraw{
            .primitive = *primitive, .indexRange = part.indexRange
        };
        draws.push_back({
            .material = part.material,
            .primitives = {primitiveDraw},
            .parameters = draw.parameters,
        });
    }
    return draws;
}

Result<std::vector<PrimitiveBatchDraw>> resolveDraws(const ModelDraw& draw) {
    if (not draw.model || not isFinite(draw.modelToWorld)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Model draw requires a model and finite transform"
        );
    }
    std::vector<Mat4f> nodeToWorld;
    nodeToWorld.reserve(draw.model->nodes().size());
    std::vector<PrimitiveBatchDraw> draws;
    for (const auto& node : draw.model->nodes()) {
        const auto& parentToWorld =
            node.parent ? nodeToWorld[*node.parent] : draw.modelToWorld;
        const auto transform = parentToWorld * node.localToParent;
        if (not isFinite(transform)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Composed model transform must be finite"
            );
        }
        nodeToWorld.push_back(transform);
        if (not node.mesh) {
            continue;
        }

        const auto parameters =
            TransformParameters::fromModelToWorld(transform);
        if (not parameters) {
            return Error::unexpected(parameters.error());
        }

        MeshDraw meshDraw{.mesh = node.mesh, .parameters = draw.parameters};
        meshDraw.parameters.blocks.push_back(
            ShaderParameterBlock::fromValue(
                Str{TransformParameters::blockName}, *parameters
            )
        );
        auto parts = resolveDraws(meshDraw);
        if (not parts) {
            return Error::unexpected(parts.error());
        }
        draws.insert(
            draws.end(), std::make_move_iterator(parts->begin()),
            std::make_move_iterator(parts->end())
        );
    }
    return draws;
}

Result<RenderItem> prepareDraw(const PrimitiveBatchDraw& draw) {
    if (not draw.material) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Primitive batch draw requires a material"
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
    auto resources = material.parameters().resources;
    resources.mergeWith(draw.parameters.resources);
    return RenderItem{
        .primitives = draw.primitives,
        .shader = *shader,
        .parameters = combineShaderParameterBlocks(
            material.parameters().blocks, draw.parameters.blocks
        ),
        .sampledResources = std::move(resources),
        .castsShadows = material.castsShadows(),
    };
}

}  // namespace

RenderRequestBuilder& RenderRequestBuilder::addScene(const Scene& scene) {
    for (const auto& entity : scene.entitiesWith<DirectionalLightComponent>()) {
        m_request.scene.directionalLights.push_back(
            entity.get<DirectionalLightComponent>().light()
        );
    }

    for (const auto& entity :
         scene.entitiesWith<Transform, PointLightComponent>()) {
        const auto& transform = entity.get<Transform>();
        const auto& light = entity.get<PointLightComponent>();
        m_request.scene.pointLights.push_back(
            light.atPosition(Vec3f{transform.entityToWorld[3]})
        );
    }

    for (const auto& entity : scene.entitiesWith<Transform, ModelComponent>()) {
        addModel({
            .model = entity.get<ModelComponent>().model,
            .modelToWorld = entity.get<Transform>().entityToWorld,
        });
    }
    return *this;
}

Result<RenderRequest> RenderRequestBuilder::build() const {
    auto request = m_request;
    for (const auto& entry : m_draws) {
        const auto draws = std::visit(
            [](const auto& draw) -> Result<std::vector<PrimitiveBatchDraw>> {
                return resolveDraws(draw);
            },
            entry
        );
        if (not draws) {
            return Error::unexpected(draws.error());
        }
        for (const auto& draw : *draws) {
            auto prepared = prepareDraw(draw);
            if (not prepared) {
                return Error::unexpected(prepared.error());
            }
            request.resources.mergeWith(prepared->sampledResources);
            request.scene.items.push_back(std::move(*prepared));
        }
    }
    return request;
}

}  // namespace sl
