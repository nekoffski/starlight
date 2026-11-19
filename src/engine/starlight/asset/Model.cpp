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

}  // namespace sl
