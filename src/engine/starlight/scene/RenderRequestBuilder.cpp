#include "RenderRequestBuilder.hh"

#include <iterator>

#include "starlight/renderer/core/TransformParameters.hh"

namespace sl {

std::vector<PrimitiveBatchDraw> RenderRequestBuilder::resolveDraws(
    const PrimitiveBatchDraw& draw
) {
    return {draw};
}

Result<std::vector<PrimitiveBatchDraw>> RenderRequestBuilder::resolveDraws(
    const MeshDraw& draw
) {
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

Result<std::vector<PrimitiveBatchDraw>> RenderRequestBuilder::resolveDraws(
    const ModelDraw& draw
) {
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
        auto parts = RenderRequestBuilder::resolveDraws(meshDraw);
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

Result<DrawGroup> RenderRequestBuilder::prepareDraw(
    const PrimitiveBatchDraw& draw
) {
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
    return DrawGroup{
        .primitives = draw.primitives,
        .shader = *shader,
        .parameters = combineShaderParameterBlocks(
            material.parameters().blocks, draw.parameters.blocks
        ),
        .sampledResources = std::move(resources),
        .castsShadows = material.castsShadows(),
    };
}

RenderRequestBuilder& RenderRequestBuilder::setScene(const Scene& scene) {
    auto background = scene.background();
    RenderScene snapshot{.diffuseIrradiance = scene.diffuseIrradiance()};
    std::vector<ModelDraw> models;

    for (const auto& entity : scene.entitiesWith<DirectionalLightComponent>()) {
        snapshot.directionalLights.push_back(
            entity.get<DirectionalLightComponent>().light()
        );
    }

    for (const auto& entity :
         scene.entitiesWith<Transform, PointLightComponent>()) {
        const auto& transform = entity.get<Transform>();
        const auto& light = entity.get<PointLightComponent>();
        snapshot.pointLights.push_back(
            light.atPosition(Vec3f{transform.entityToWorld()[3]})
        );
    }

    for (const auto& entity : scene.entitiesWith<Transform, ModelComponent>()) {
        models.push_back({
            .model = entity.get<ModelComponent>().model,
            .modelToWorld = entity.get<Transform>().entityToWorld(),
        });
    }

    m_request.scene = std::move(snapshot);
    m_sceneModels = std::move(models);
    m_background = std::move(background);
    return *this;
}

Result<RenderRequest> RenderRequestBuilder::build() const {
    auto request = m_request;
    if (const auto* background = std::get_if<Skybox>(&m_background)) {
        const auto skybox = background->snapshot();
        if (not skybox) {
            return Error::unexpected(skybox.error());
        }
        request.scene.background = *skybox;
    }

    const auto appendItems = [&](const auto& source) -> Result<void> {
        const Result<std::vector<PrimitiveBatchDraw>> draws =
            RenderRequestBuilder::resolveDraws(source);
        if (not draws) {
            return Error::unexpected(draws.error());
        }
        for (const auto& draw : *draws) {
            auto item = RenderRequestBuilder::prepareDraw(draw);
            if (not item) {
                return Error::unexpected(item.error());
            }
            request.resources.mergeWith(item->sampledResources);
            request.scene.drawGroups.push_back(std::move(*item));
        }
        return {};
    };

    for (const auto& model : m_sceneModels) {
        if (const auto r = appendItems(model); not r) {
            return Error::unexpected(r.error());
        }
    }
    for (const auto& entry : m_draws) {
        if (const auto r = std::visit(appendItems, entry); not r) {
            return Error::unexpected(r.error());
        }
    }
    return request;
}

}  // namespace sl
