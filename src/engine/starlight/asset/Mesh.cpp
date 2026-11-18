#include "Mesh.hh"

namespace sl {

Mesh::Mesh(std::vector<MeshPart> parts, Guard) : m_parts(std::move(parts)) {}

Result<MeshRef> Mesh::create(std::vector<MeshPart> parts) {
    if (parts.empty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Mesh requires at least one part"
        );
    }
    for (const auto& part : parts) {
        if (not part.material) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Mesh part requires a material"
            );
        }
        const auto geometry = part.geometry.handle();
        if (not geometry) {
            return Error::unexpected(geometry.error());
        }
    }
    return std::make_shared<const Mesh>(std::move(parts), Guard{});
}

}  // namespace sl
