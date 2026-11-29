#include "Model.hh"

namespace sl {

Model::Model(std::vector<ModelNode> nodes, Guard) : m_nodes(std::move(nodes)) {}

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
    return std::make_shared<const Model>(std::move(nodes), Guard{});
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
