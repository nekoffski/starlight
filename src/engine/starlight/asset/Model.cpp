#include "Model.hh"

#include <algorithm>

namespace sl {

Model::Model(std::vector<ModelNode> nodes, Guard) : m_nodes(std::move(nodes)) {}

Result<void> Model::initializeBounds() {
    const bool hasMesh = std::ranges::any_of(m_nodes, [](const auto& node) {
        return bool(node.mesh);
    });
    if (not hasMesh) {
        return {};
    }

    const auto nodeToModel = nodeTransforms(Mat4f{1});
    if (not nodeToModel) {
        return Error::unexpected(nodeToModel.error());
    }

    for (size_t i = 0; i < m_nodes.size(); ++i) {
        if (not m_nodes[i].mesh) {
            continue;
        }
        for (const auto& part : m_nodes[i].mesh->parts()) {
            const auto localBounds = part.geometry.bounds();
            if (not localBounds) {
                return Error::unexpected(localBounds.error());
            }
            const auto modelBounds =
                localBounds->transformed((*nodeToModel)[i]);
            if (not modelBounds) {
                return Error::unexpected(modelBounds.error());
            }
            m_bounds = m_bounds.united(*modelBounds);
        }
    }
    return {};
}

Result<std::vector<Mat4f>> Model::nodeTransforms(
    const Mat4f& modelToWorld
) const {
    std::vector<Mat4f> nodeToWorld;
    nodeToWorld.reserve(m_nodes.size());
    for (const auto& node : m_nodes) {
        const auto& parentToWorld =
            node.parent ? nodeToWorld[*node.parent] : modelToWorld;
        const auto transform = parentToWorld * node.localToParent;
        if (not isFinite(transform)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Composed model transform must be finite"
            );
        }
        nodeToWorld.push_back(transform);
    }
    return nodeToWorld;
}

Result<ModelRef> Model::create(std::vector<ModelNode> nodes) {
    if (nodes.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Model requires at least one node"
        );
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& node = nodes[i];
        if (node.parent && *node.parent >= i) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Model parents must precede their children"
            );
        }
        if (not isFinite(node.localToParent)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Model node transform must be finite"
            );
        }
    }
    auto model = std::make_shared<Model>(std::move(nodes), Guard{});
    if (const auto result = model->initializeBounds(); not result) {
        return Error::unexpected(result.error());
    }
    return model;
}

Result<ModelRef> Model::fromGeometry(
    const GeometryRef& geometry, const MaterialRef& material, Str name
) {
    auto mesh = Mesh::create({{.geometry = geometry, .material = material}});
    if (not mesh) {
        return Error::unexpected(mesh.error());
    }

    return create({{.name = std::move(name), .mesh = std::move(*mesh)}});
}

}  // namespace sl
