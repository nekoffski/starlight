#include "GltfTangents.hh"

#include <mikktspace.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <span>
#include <vector>

#include "starlight/geometry/GeometryDataBuilder.hh"

namespace sl {
namespace {

struct TriangleCorners {
    std::span<const Vertex3> vertices;
    std::span<const u32> indices;
    std::vector<Vec4f> tangents;

    static TriangleCorners& from(const SMikkTSpaceContext* context) {
        return *static_cast<TriangleCorners*>(context->m_pUserData);
    }

    const Vertex3& vertex(int face, int corner) const {
        return vertices[indices[face * 3 + corner]];
    }
};

SMikkTSpaceInterface callbacks() {
    SMikkTSpaceInterface api{};
    api.m_getNumFaces = [](const SMikkTSpaceContext* ctx) {
        return static_cast<int>(TriangleCorners::from(ctx).indices.size() / 3);
    };
    api.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, int) {
        return 3;
    };
    api.m_getPosition = [](const SMikkTSpaceContext* ctx, float* value,
                           int face, int corner) {
        const auto& p =
            TriangleCorners::from(ctx).vertex(face, corner).position;
        value[0] = p.x;
        value[1] = p.y;
        value[2] = p.z;
    };
    api.m_getNormal = [](const SMikkTSpaceContext* ctx, float* value, int face,
                         int corner) {
        const auto& n = TriangleCorners::from(ctx).vertex(face, corner).normal;
        value[0] = n.x;
        value[1] = n.y;
        value[2] = n.z;
    };
    api.m_getTexCoord = [](const SMikkTSpaceContext* ctx, float* value,
                           int face, int corner) {
        const auto& uv =
            TriangleCorners::from(ctx).vertex(face, corner).texCoord;
        value[0] = uv.x;
        value[1] = uv.y;
    };
    api.m_setTSpaceBasic = [](const SMikkTSpaceContext* ctx, const float* t,
                              float sign, int face, int corner) {
        TriangleCorners::from(ctx).tangents[face * 3 + corner] = {
            t[0], t[1], t[2], sign
        };
    };
    return api;
}

struct SplitVertex {
    Vec4f tangent;
    u32 index;
};

}  // namespace

Result<GeometryData> GltfTangents::generate(
    std::span<const Vertex3> vertices, std::span<const u32> indices,
    u64 byteBudget
) {
    // MikkTSpace uses signed face indices and produces one result per corner.
    constexpr u64 maxCorners = 4 * 1024 * 1024;
    if (indices.empty() || indices.size() % 3 != 0 ||
        indices.size() > maxCorners || indices.size_bytes() > byteBudget) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Invalid glTF tangent generation size"
        );
    }

    TriangleCorners corners{
        vertices, indices, std::vector<Vec4f>(indices.size())
    };
    auto api = callbacks();
    const SMikkTSpaceContext context{&api, &corners};
    if (not genTangSpaceDefault(&context)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Could not generate glTF tangents"
        );
    }

    // A collapsed chart has no local frame. MikkTSpace can propagate a
    // neighboring tangent into these corners, so explicitly disable it.
    for (u64 i = 0; i < indices.size(); i += 3) {
        const auto uv = vertices[indices[i]].texCoord;
        const auto u = vertices[indices[i + 1]].texCoord - uv;
        const auto v = vertices[indices[i + 2]].texCoord - uv;
        const auto area = u.x * v.y - u.y * v.x;
        if (area == 0.0f || not std::isfinite(area)) {
            std::fill_n(corners.tangents.begin() + i, 3, Vec4f{0.0f});
        }
    }

    // One source index can describe both sides of a mirrored UV seam.
    const auto vertexLimit =
        (byteBudget - indices.size_bytes()) / sizeof(Vertex3);
    std::vector<std::vector<SplitVertex>> splits(vertices.size());
    GeometryDataBuilder<Vertex3> builder;
    u32 count = 0;
    for (u64 i = 0; i < indices.size(); ++i) {
        const auto source = indices[i];
        const auto tangent = corners.tangents[i];
        auto& candidates = splits[source];
        auto match =
            std::ranges::find(candidates, tangent, &SplitVertex::tangent);
        if (match == candidates.end()) {
            if (count >= vertexLimit) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "glTF exceeds the decoded geometry byte limit after "
                    "tangent splits"
                );
            }
            auto vertex = vertices[source];
            vertex.tangent = tangent;
            builder.addVertex(vertex);
            candidates.push_back({tangent, count++});
            match = std::prev(candidates.end());
        }
        builder.addIndex(match->index);
    }
    return builder.build();
}

}  // namespace sl
